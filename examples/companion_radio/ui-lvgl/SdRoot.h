#pragma once
// Where the memory card is mounted: "/sdcard" on the board and in the
// browser's MEMFS; the native tests (variants/sim/platformio.ini,
// env:native_lvgl) keep theirs in a folder of the build's.
#ifndef SD_ROOT
  #define SD_ROOT "/sdcard"
#endif
