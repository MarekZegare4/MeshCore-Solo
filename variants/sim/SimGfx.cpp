// Adafruit_GFX for the native builds (build_wasm.sh compiles it itself): with
// ARDUINO set for this file alone, as target.cpp does and for its reason.
#if defined(DISPLAY_CLASS) && !defined(__EMSCRIPTEN__)
  #define ARDUINO 100
  #include "thirdparty/gfx/Adafruit_GFX.cpp"
#endif
