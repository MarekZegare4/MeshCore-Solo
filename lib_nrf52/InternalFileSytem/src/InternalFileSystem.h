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

#ifndef INTERNALFILESYSTEM_H_
#define INTERNALFILESYSTEM_H_

#include "Adafruit_LittleFS.h"

class InternalFileSystem : public Adafruit_LittleFS
{
  public:
    InternalFileSystem(void);

    // overwrite to also perform low level format (sector erase of whole flash region)
    bool begin(void);

    // How begin() found it: 0 mounted, 1 files moved from the legacy area,
    // 2 formatted (nothing to keep).
    uint8_t bootState(void) const { return _boot_state; }

    // Unmount and erase the filesystem's own area (INTERNAL_FS_ADDR), so the
    // next begin() moves the legacy area's files over again. For tests: false
    // where the filesystem is the legacy area itself.
    bool eraseOwnArea(void);

    // The files as they are now put into the legacy area, over what it held:
    // for tests, before eraseOwnArea(), so that the move brings back the key
    // and the settings in use, not an old firmware's (or none). False where
    // there is no area of our own, or when they don't fit.
    bool copyToLegacy(void);

    // The core's own area (7 pages under the bootloader), whose files begin()
    // moves into ours.
    static uint32_t legacyAddr(void);
    static uint32_t legacySize(void);

  private:
    uint8_t _boot_state = 0;
    bool _moveFromLegacy(void);   // the files of the core's own area into ours (INTERNAL_FS_ADDR)
};

extern InternalFileSystem InternalFS;

#endif /* INTERNALFILESYSTEM_H_ */
