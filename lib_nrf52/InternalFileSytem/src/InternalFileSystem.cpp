/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 hathach for Adafruit Industries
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

#include "InternalFileSystem.h"
#include "flash/flash_nrf5x.h"

// The area the core has always used: 7 pages under the bootloader, in
// 128-byte blocks behind the 4 KB page cache. A block erase there rewrites
// the whole page, so a power cut during it can take out both halves of a
// metadata pair (upstream #3401).
#ifdef NRF52840_XXAA
  #define LEGACY_ADDR         0xED000
#else
  #define LEGACY_ADDR         0x6D000
#endif
#define LEGACY_SIZE           (7*FLASH_NRF52_PAGE_SIZE)
#define LEGACY_BLOCK          128

// -D INTERNAL_FS_ADDR / INTERNAL_FS_SIZE: an area of its own in 4 KB blocks,
// one page each, written straight to flash: an erase takes out only the block
// littlefs asked for. Its files come over from the legacy area once (begin()).
// Only where nothing else uses that flash: the solo builds whose contacts
// live on QSPI flash, so 0xD4000.. is not ExtraFS.
#if defined(INTERNAL_FS_ADDR) && defined(INTERNAL_FS_SIZE)
  #define FS_ADDR             INTERNAL_FS_ADDR
  #define FS_SIZE             INTERNAL_FS_SIZE
  #define FS_BLOCK            FLASH_NRF52_PAGE_SIZE
  #define FS_OWN_AREA         1
  #if (FS_ADDR % FLASH_NRF52_PAGE_SIZE) || (FS_SIZE % FLASH_NRF52_PAGE_SIZE) || (FS_SIZE < LEGACY_SIZE + 8*FLASH_NRF52_PAGE_SIZE) || (FS_ADDR + FS_SIZE > LEGACY_ADDR)
    #error "INTERNAL_FS_ADDR/SIZE: whole pages, below the legacy area, room for its copy and 8 blocks more"
  #endif
#else
  #define FS_ADDR             LEGACY_ADDR
  #define FS_SIZE             LEGACY_SIZE
  #define FS_BLOCK            LEGACY_BLOCK
  #define FS_OWN_AREA         0
#endif

//--------------------------------------------------------------------+
// LFS Disk IO: the area is the config's context, its start address
//--------------------------------------------------------------------+

static inline uint32_t lba2addr(const struct lfs_config *c, lfs_block_t block, lfs_off_t off)
{
  return (uint32_t) c->context + block * c->block_size + off;
}

static int _internal_flash_read (const struct lfs_config *c, lfs_block_t block, lfs_off_t off, void *buffer, lfs_size_t size)
{
  uint32_t const addr = lba2addr(c, block, off);
  if ( c->block_size >= FLASH_NRF52_PAGE_SIZE )
  {
    memcpy(buffer, (void const *) addr, size);   // no page of it is ever in the cache
    return 0;
  }
  VERIFY( flash_nrf5x_read(buffer, addr, size) > 0, LFS_ERR_IO);
  return 0;
}

// Program a region in a block. The block must have previously
// been erased. Negative error codes are propogated to the user.
static int _internal_flash_prog (const struct lfs_config *c, lfs_block_t block, lfs_off_t off, const void *buffer, lfs_size_t size)
{
  uint32_t const addr = lba2addr(c, block, off);
  if ( c->block_size >= FLASH_NRF52_PAGE_SIZE )
  {
    return flash_nrf5x_program(addr, buffer, size) ? 0 : LFS_ERR_IO;
  }
  VERIFY( flash_nrf5x_write(addr, buffer, size), LFS_ERR_IO);
  return 0;
}

// Erase a block. A block must be erased before being programmed.
static int _internal_flash_erase (const struct lfs_config *c, lfs_block_t block)
{
  uint32_t const addr = lba2addr(c, block, 0);
  if ( c->block_size >= FLASH_NRF52_PAGE_SIZE )
  {
    return flash_nrf5x_erase_page(addr) ? 0 : LFS_ERR_IO;
  }

  // a block inside a page: 0xFF written through the cache
  for ( lfs_size_t i = 0; i < c->block_size; i++ )
  {
    flash_nrf5x_write8(addr + i, 0xFF);
  }
  return 0;
}

// Sync the state of the underlying block device.
static int _internal_flash_sync (const struct lfs_config *c)
{
  if ( c->block_size < FLASH_NRF52_PAGE_SIZE ) flash_nrf5x_flush();
  return 0;
}

// littlefs 2. A commit is padded to prog_size, so a small one keeps many
// commits in a metadata block before it has to be compacted. cache_size is
// also the largest file kept inline, in its directory's metadata.
static struct lfs_config _InternalFSConfig =
{
  .context = (void*) FS_ADDR,

  .read = _internal_flash_read,
  .prog = _internal_flash_prog,
  .erase = _internal_flash_erase,
  .sync = _internal_flash_sync,

  .read_size = 16,
  .prog_size = 16,
  .block_size = FS_BLOCK,
  .block_count = FS_SIZE / FS_BLOCK,
  .block_cycles = 512,
#if FS_OWN_AREA
  .cache_size = 256,        // files to 256 bytes inline: ids, bonds, small settings
  .lookahead_size = 8,      // bytes: a bit per block
#else
  .cache_size = LEGACY_BLOCK,
  .lookahead_size = 32,     // 224 blocks
#endif

  // Buffers (NULL: allocated by littlefs)
  .read_buffer = NULL,
  .prog_buffer = NULL,
  .lookahead_buffer = NULL
};

InternalFileSystem InternalFS;

#if FS_OWN_AREA
//--------------------------------------------------------------------+
// The move from the legacy area. The legacy area is only read: a firmware
// from before the move still finds its files there. Its pages are copied raw
// into the top of the new area and mounted there (a littlefs 1 copy converted
// first, lfs_migrate() writing the copy). The files go into a filesystem on
// the rest of the area, which is grown over the copy only once they are all
// in: until then the superblock says fewer blocks, begin()'s mount refuses
// it, and a power cut anywhere means the move starts again from the start.
//--------------------------------------------------------------------+

#define COPY_ADDR   (FS_ADDR + FS_SIZE - LEGACY_SIZE)

static bool copy_pages (uint32_t dst, uint32_t src, uint32_t len)
{
  uint32_t buf[64];   // via RAM: sd_flash_write() takes its source from RAM
  for ( uint32_t at = 0; at < len; at += FLASH_NRF52_PAGE_SIZE )
  {
    VERIFY(flash_nrf5x_erase_page(dst + at));
    for ( uint32_t o = 0; o < FLASH_NRF52_PAGE_SIZE; o += sizeof(buf) )
    {
      memcpy(buf, (void const *) (src + at + o), sizeof(buf));
      VERIFY(flash_nrf5x_program(dst + at + o, buf, sizeof(buf)));
    }
  }
  return true;
}

// path's tree from one filesystem into the other, depth first. path is
// extended in place (cap bytes); info is shared by every level.
static int copy_tree (lfs_t* from, lfs_t* to, char* path, size_t cap, struct lfs_info* info)
{
  lfs_dir_t dir;
  int err = lfs_dir_open(from, &dir, path);
  if ( err ) return err;
  size_t const len = strlen(path);
  bool const root = (len == 1);
  int rc;
  while ( (rc = lfs_dir_read(from, &dir, info)) > 0 )
  {
    if ( !strcmp(info->name, ".") || !strcmp(info->name, "..") ) continue;
    size_t const at = root ? len : len + 1;
    if ( at + strlen(info->name) + 1 > cap ) { err = LFS_ERR_NAMETOOLONG; break; }
    path[len] = '/';
    strcpy(path + at, info->name);

    if ( info->type == LFS_TYPE_DIR )
    {
      err = lfs_mkdir(to, path);
      if ( err == LFS_ERR_OK || err == LFS_ERR_EXIST ) err = copy_tree(from, to, path, cap, info);
    }
    else
    {
      lfs_file_t in, out;
      err = lfs_file_open(from, &in, path, LFS_O_RDONLY);
      if ( !err )
      {
        err = lfs_file_open(to, &out, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC);
        if ( !err )
        {
          uint8_t buf[64];
          lfs_ssize_t n;
          while ( (n = lfs_file_read(from, &in, buf, sizeof(buf))) > 0 )
          {
            if ( lfs_file_write(to, &out, buf, n) != n ) { n = LFS_ERR_IO; break; }
          }
          if ( n < 0 ) err = (int) n;
          int const cerr = lfs_file_close(to, &out);
          if ( !err ) err = cerr;
        }
        lfs_file_close(from, &in);
      }
    }
    path[len] = 0;
    if ( root ) path[0] = '/';
    if ( err ) break;
  }
  lfs_dir_close(from, &dir);
  return err ? err : (rc < 0 ? rc : LFS_ERR_OK);
}

// Into _lfs's filesystem, not mounted. True when the files came over, false
// when there are none to keep (a new device, or a legacy area past reading)
// or the move failed: begin() formats the area.
bool InternalFileSystem::_moveFromLegacy (void)
{
  if ( !copy_pages(COPY_ADDR, LEGACY_ADDR, LEGACY_SIZE) ) return false;

  struct lfs_config old_cfg = _InternalFSConfig;
  old_cfg.context = (void*) COPY_ADDR;
  old_cfg.block_size = LEGACY_BLOCK;
  old_cfg.block_count = LEGACY_SIZE / LEGACY_BLOCK;
  old_cfg.cache_size = LEGACY_BLOCK;
  old_cfg.lookahead_size = 32;

  // The new filesystem, short of the copy's pages for now.
  struct lfs_config new_cfg = _InternalFSConfig;
  new_cfg.block_count = (FS_SIZE - LEGACY_SIZE) / FS_BLOCK;

  lfs_t* old_fs = (lfs_t*) rtos_malloc(sizeof(lfs_t));
  if ( !old_fs ) return false;
  varclr(old_fs);

  // A littlefs 1 copy is converted (lfs_migrate() refuses a v1 tail list
  // that loops: lfs.c's lfs1_mount()). Neither: nothing to keep.
  int err = lfs_mount(old_fs, &old_cfg);
  if ( err && lfs_migrate(old_fs, &old_cfg) == LFS_ERR_OK ) err = lfs_mount(old_fs, &old_cfg);
  flash_nrf5x_flush();   // the copy's last cached page
  if ( err )
  {
    rtos_free(old_fs);
    return false;
  }

  bool ok = false;
  if ( lfs_format(&_lfs, &new_cfg) == LFS_ERR_OK && lfs_mount(&_lfs, &new_cfg) == LFS_ERR_OK )
  {
    char path[128] = "/";
    struct lfs_info info;
    ok = copy_tree(old_fs, &_lfs, path, sizeof(path), &info) == LFS_ERR_OK;
    // The copy's pages join the filesystem: the move is done.
    if ( ok ) ok = lfs_fs_grow(&_lfs, FS_SIZE / FS_BLOCK) == LFS_ERR_OK;
    lfs_unmount(&_lfs);
  }
  lfs_unmount(old_fs);
  rtos_free(old_fs);
  return ok;
}
#endif

uint32_t InternalFileSystem::legacyAddr (void) { return LEGACY_ADDR; }
uint32_t InternalFileSystem::legacySize (void) { return LEGACY_SIZE; }

bool InternalFileSystem::copyToLegacy (void)
{
#if FS_OWN_AREA
  struct lfs_config cfg = _InternalFSConfig;
  cfg.context = (void*) LEGACY_ADDR;
  cfg.block_size = LEGACY_BLOCK;
  cfg.block_count = LEGACY_SIZE / LEGACY_BLOCK;
  cfg.cache_size = LEGACY_BLOCK;
  cfg.lookahead_size = 32;

  for ( uint32_t addr = LEGACY_ADDR; addr < LEGACY_ADDR + LEGACY_SIZE; addr += FLASH_NRF52_PAGE_SIZE )
  {
    VERIFY( flash_nrf5x_erase_page(addr) );
  }
  lfs_t* fs = (lfs_t*) rtos_malloc(sizeof(lfs_t));
  if ( !fs ) return false;
  varclr(fs);
  bool ok = false;
  if ( lfs_format(fs, &cfg) == LFS_ERR_OK && lfs_mount(fs, &cfg) == LFS_ERR_OK )
  {
    char path[128] = "/";
    struct lfs_info info;
    ok = copy_tree(&_lfs, fs, path, sizeof(path), &info) == LFS_ERR_OK;
    if ( lfs_unmount(fs) != LFS_ERR_OK ) ok = false;
  }
  flash_nrf5x_flush();
  rtos_free(fs);
  return ok;
#else
  return false;
#endif
}

bool InternalFileSystem::eraseOwnArea (void)
{
#if FS_OWN_AREA
  end();
  for ( uint32_t addr = FS_ADDR; addr < FS_ADDR + FS_SIZE; addr += FLASH_NRF52_PAGE_SIZE )
  {
    VERIFY( flash_nrf5x_erase_page(addr) );
  }
  return true;
#else
  return false;
#endif
}

//--------------------------------------------------------------------+
//
//--------------------------------------------------------------------+

InternalFileSystem::InternalFileSystem(void)
  : Adafruit_LittleFS(&_InternalFSConfig)
{

}

bool InternalFileSystem::begin(void)
{
  if ( Adafruit_LittleFS::begin() ) return true;

#if FS_OWN_AREA
  // Not there yet, or a move cut short: bring the legacy area's files over.
  bool const moved = _moveFromLegacy();
#else
  // A littlefs 1 filesystem (from a firmware before littlefs 2) is converted
  // where it is, keeping its files.
  bool const moved = lfs_migrate(&_lfs, &_InternalFSConfig) == LFS_ERR_OK;
#endif
  if ( moved && Adafruit_LittleFS::begin() ) { _boot_state = 1; return true; }
  _boot_state = 2;

  // Nothing to keep: erase all sectors, then format and mount again.
  for ( uint32_t addr = FS_ADDR; addr < FS_ADDR + FS_SIZE; addr += FLASH_NRF52_PAGE_SIZE )
  {
    VERIFY( flash_nrf5x_erase_page(addr) );
  }
  this->format();

  // mount again if still failed, give up
  return Adafruit_LittleFS::begin();
}
