#pragma once
// Forced into the sanitizer builds (-include): glibc declares these never to
// take a null pointer, not even for 0 bytes, and UBSan stops there on Linux.
// macOS has no such declaration, so without this only CI saw it.
#include <string.h>
#ifdef __APPLE__
#undef memcpy    // _FORTIFY_SOURCE's macros; ASan checks what they do
#undef memmove
#undef memset
#ifdef __cplusplus
extern "C" {
#endif
void* memcpy(void*, const void*, size_t) __attribute__((nonnull(1, 2)));
void* memmove(void*, const void*, size_t) __attribute__((nonnull(1, 2)));
void* memset(void*, int, size_t) __attribute__((nonnull(1)));
int   memcmp(const void*, const void*, size_t) __attribute__((nonnull(1, 2)));
#ifdef __cplusplus
}
#endif
#endif
