/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach for Adafruit Industries
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "flash_nrf5x.h"
#include "flash_cache.h"
#include "nrf_sdm.h"
#include "nrf_soc.h"
#include "delay.h"
#include "rtos.h"

#ifdef NRF52840_XXAA
  #define BOOTLOADER_ADDR        0xF4000
#else
  #define BOOTLOADER_ADDR        0x74000
#endif

// How many retry attempts when performing flash operations
#define MAX_RETRY 20

// defined in linker script
extern uint32_t __flash_arduino_start[];
//extern uint32_t __flash_arduino_end[];

//--------------------------------------------------------------------+
// MACRO TYPEDEF CONSTANT ENUM DECLARATION
//--------------------------------------------------------------------+
static SemaphoreHandle_t _sem = NULL;
static uint32_t _flash_op_result = NRF_EVT_FLASH_OPERATION_SUCCESS;

// Flash Abstraction Layer
static bool fal_erase (uint32_t addr);
static uint32_t fal_program (uint32_t dst, void const * src, uint32_t len);
static uint32_t fal_read (void* dst, uint32_t src, uint32_t len);
static bool fal_verify (uint32_t addr, void const * buf, uint32_t len);
static bool fal_sub_program (uint32_t dst, void const * src, uint32_t len);

static uint8_t _cache_buffer[FLASH_CACHE_SIZE] __attribute__((aligned(4)));

static flash_cache_t _cache =
{
  .erase      = fal_erase,
  .program    = fal_program,
  .read       = fal_read,
  .verify     = fal_verify,

  .cache_addr = FLASH_CACHE_INVALID_ADDR,
  .cache_buf  = _cache_buffer
};

void flash_nrf5x_event_cb (uint32_t event) {
  if ( _sem ) {
    // Record the result, for consumption by fal_erase or fal_program
    // Used to reattempt failed operations
    _flash_op_result = event;

    // Signal to fal_erase or fal_program that our async flash op is now complete
    xSemaphoreGive(_sem);
  }
}

// When soft device is enabled, flash ops are async
// Eventual success is reported via callback, which we await
static uint32_t wait_for_async_flash_op_completion(void) {
  uint8_t sd_en = 0;
  (void) sd_softdevice_is_enabled(&sd_en);

  if (sd_en) {
    xSemaphoreTake(_sem, portMAX_DELAY);
    return (_flash_op_result == NRF_EVT_FLASH_OPERATION_SUCCESS) ? NRF_SUCCESS : NRF_ERROR_TIMEOUT;
  } else {
    return NRF_SUCCESS;
  }
}

//--------------------------------------------------------------------+
// Application API
//--------------------------------------------------------------------+
// One lock round every call below. The page cache is one for every
// filesystem written through it (InternalFS's 128-byte blocks, ExtraFS), and
// so is the semaphore the SoftDevice's completion event gives. Each
// filesystem's mutex orders its own operations but not the two against each
// other, and they run on different tasks (a bond save on Bluefruit's callback
// task, a contacts save on the loop): a write preempted in the middle of its
// copy into the page carried on into the other's page once that one had been
// loaded, and an erase could take the other's completion event. Recursive, and
// skipped until the scheduler runs.
static SemaphoreHandle_t _lock = NULL;
static StaticSemaphore_t _lock_storage;

static bool lock_take (void)
{
  if ( xTaskGetSchedulerState() != taskSCHEDULER_RUNNING ) return false;
  if ( _lock == NULL )
  {
    taskENTER_CRITICAL();
    if ( _lock == NULL ) _lock = xSemaphoreCreateRecursiveMutexStatic(&_lock_storage);
    taskEXIT_CRITICAL();
  }
  xSemaphoreTakeRecursive(_lock, portMAX_DELAY);
  return true;
}

static void lock_give (bool taken)
{
  if ( taken ) xSemaphoreGiveRecursive(_lock);
}

void flash_nrf5x_flush (void)
{
  bool const t = lock_take();
  flash_cache_flush(&_cache);
  lock_give(t);
}

int flash_nrf5x_write (uint32_t dst, void const * src, uint32_t len)
{
  // Softdevice region
  VERIFY(dst >= ((uint32_t) __flash_arduino_start), -1);

  // Bootloader region
  VERIFY(dst < BOOTLOADER_ADDR, -1);

  bool const t = lock_take();
  int const r = flash_cache_write(&_cache, dst, src, len);
  lock_give(t);
  return r;
}

int flash_nrf5x_read (void* dst, uint32_t src, uint32_t len)
{
  bool const t = lock_take();
  int const r = flash_cache_read(&_cache, dst, src, len);
  lock_give(t);
  return r;
}

bool flash_nrf5x_erase(uint32_t addr)
{
  bool const t = lock_take();
  bool const r = fal_erase(addr);
  lock_give(t);
  return r;
}

// Direct access, for a filesystem whose blocks are whole pages: no cache in
// between, so an erase takes out only the block littlefs asked for. A page the
// cache still holds is written out first, or a later flush would put it back.
static void settle_cache_for (uint32_t addr, uint32_t len)
{
  uint32_t const ca = _cache.cache_addr;
  if ( ca != FLASH_CACHE_INVALID_ADDR && addr < ca + FLASH_CACHE_SIZE && ca < addr + len )
  {
    flash_cache_flush(&_cache);
  }
}

bool flash_nrf5x_erase_page (uint32_t addr)
{
  VERIFY((addr & (FLASH_NRF52_PAGE_SIZE - 1)) == 0);
  VERIFY(addr >= ((uint32_t) __flash_arduino_start) && addr < BOOTLOADER_ADDR);
  bool const t = lock_take();
  settle_cache_for(addr, FLASH_NRF52_PAGE_SIZE);
  bool const r = fal_erase(addr);
  lock_give(t);
  return r;
}

bool flash_nrf5x_program (uint32_t dst, void const * src, uint32_t len)
{
  VERIFY((dst & 3) == 0 && (len & 3) == 0);
  VERIFY(dst >= ((uint32_t) __flash_arduino_start) && dst + len <= BOOTLOADER_ADDR);
  bool const t = lock_take();
  settle_cache_for(dst, len);
  bool ok = true;

  // sd_flash_write() takes whole words from a word-aligned source; S140 v6.1.1
  // asserts on a whole page in one write (see fal_program), so at most half.
  uint8_t const * src8 = (uint8_t const *) src;
  uint32_t bounce[64];
  while ( len )
  {
    uint32_t n = len < FLASH_NRF52_PAGE_SIZE / 2 ? len : FLASH_NRF52_PAGE_SIZE / 2;
    void const * from = src8;
    if ( ((uint32_t) src8) & 3 )
    {
      if ( n > sizeof(bounce) ) n = sizeof(bounce);
      memcpy(bounce, src8, n);
      from = bounce;
    }
    if ( !fal_sub_program(dst, from, n) ) { ok = false; break; }
    dst += n;
    src8 += n;
    len -= n;
  }
  lock_give(t);
  return ok;
}

//--------------------------------------------------------------------+
// HAL for caching
//--------------------------------------------------------------------+
// The semaphore the SoftDevice's completion event gives: made on the first
// flash operation, whichever kind it is.
#ifdef SOLO_TEST_HOOKS
volatile int32_t  flash_nrf5x_cut_in = -1;
volatile uint32_t flash_nrf5x_ops = 0;

void flash_nrf5x_cut_point (void)
{
  flash_nrf5x_ops++;
  if ( flash_nrf5x_cut_in > 0 && --flash_nrf5x_cut_in == 0 ) NVIC_SystemReset();
}
#define CUT_POINT() flash_nrf5x_cut_point()
#else
#define CUT_POINT()
#endif

static bool flash_sem_ready (void)
{
  if ( _sem == NULL ) _sem = xSemaphoreCreateBinary();
  return _sem != NULL;
}

static bool fal_erase (uint32_t addr)
{
  VERIFY(flash_sem_ready());
  CUT_POINT();

  // Erase the page: Multiple attempts if needed
  for (uint8_t attempt = 0; attempt < MAX_RETRY; ++attempt) {
    if (NRF_SUCCESS == sd_flash_page_erase(addr / FLASH_NRF52_PAGE_SIZE)) {
      if (NRF_SUCCESS == wait_for_async_flash_op_completion()) {
        return true;
      }
    }
    delay(1);
  }
  return false;
}

// helper for fal_program()
static bool fal_sub_program(uint32_t dst, void const * src, uint32_t len) {
  VERIFY(flash_sem_ready());
  CUT_POINT();
  for (uint8_t attempt = 0; attempt < MAX_RETRY; ++attempt) {
    if (NRF_SUCCESS == sd_flash_write((uint32_t*) dst, (uint32_t const *) src, len/4)) {
      if (NRF_SUCCESS == wait_for_async_flash_op_completion()) {
        return true;
      }
    }
    delay(1);
  }
  return false;
}

static uint32_t fal_program (uint32_t dst, void const * src, uint32_t len) {
#if NRF52832_XXAA
  VERIFY(fal_sub_program(dst, src, len), 0);
#else
  // Somehow S140 v6.1.1 assert an error when writing a whole page
  // https://devzone.nordicsemi.com/f/nordic-q-a/40088/sd_flash_write-cause-nrf_fault_id_sd_assert
  // Workaround: write half page at a time.
  VERIFY(fal_sub_program(dst, src, len/2), 0); // 1st half

  dst += len/2;
  src += len/2;
  VERIFY(fal_sub_program(dst, src, len/2), 0); // 2nd half
#endif

  return len;
}

static uint32_t fal_read (void* dst, uint32_t src, uint32_t len)
{
  memcpy(dst, (void*) src, len);
  return len;
}

static bool fal_verify (uint32_t addr, void const * buf, uint32_t len)
{
  return 0 == memcmp((void*) addr, buf, len);
}
