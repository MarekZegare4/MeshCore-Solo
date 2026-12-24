#pragma once
// A file on the SD card written over whole, so that a power cut leaves the old
// one or the new one. FAT's rename doesn't replace a file, so between removing
// the old one and naming the new there's a moment with neither: <path>.new is
// whole by then (synced to the card first), and recover() puts it in place.
// <path>.tmp is one still being written, never read.

#include "../TextFit.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

// A folder's names, `max` of them at most: a full list keeps the greatest --
// the newest, where the names carry the date. In no order yet.
template <size_t W>
static void keepNewest(char (*names)[W], int& n, int max, const char* name) {
  int at = n;
  if (n < max) n++;
  else {
    at = 0;
    for (int i = 1; i < n; i++) if (strcmp(names[i], names[at]) < 0) at = i;
    if (strcmp(name, names[at]) <= 0) return;
  }
  textfit::copy(names[at], W, name);
}

namespace cardfile {

static const size_t PATH_MAX_LEN = 104;   // with the suffix

// To write path anew; finish() it. NULL: can't.
static FILE* begin(const char* path) {
  char tmp[PATH_MAX_LEN];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  return fopen(tmp, "wb");
}

// Before path is read, or written in place: what a cut-short finish() left.
static void recover(const char* path) {
  char nw[PATH_MAX_LEN];
  struct stat st;
  snprintf(nw, sizeof(nw), "%s.new", path);
  if (stat(nw, &st) != 0) return;
  remove(path);
  rename(nw, path);
}

// f (from begin()) closed and put in path's place. `ok`: everything was
// written. False: path is as it was.
static bool finish(FILE* f, const char* path, bool ok) {
  char tmp[PATH_MAX_LEN], nw[PATH_MAX_LEN];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  snprintf(nw, sizeof(nw), "%s.new", path);
  ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
  ok = fclose(f) == 0 && ok;
  if (ok) {
    remove(nw);
    ok = rename(tmp, nw) == 0;
  }
  if (!ok) { remove(tmp); return false; }
  recover(path);
  return true;
}

// recover() for every file of a folder.
static void recoverAll(const char* dir) {
  static const int MAX = 16;   // one is the most a power cut leaves
  char (*found)[64] = (char(*)[64])malloc(MAX * 64);
  if (!found) return;
  int n = 0;
  if (DIR* d = opendir(dir)) {   // collected first: FAT's folder isn't changed while it's read
    while (struct dirent* e = readdir(d)) {
      const size_t l = strlen(e->d_name);
      if (l > 4 && l < 64 && !strcmp(e->d_name + l - 4, ".new") && n < MAX) snprintf(found[n++], 64, "%.*s", (int)(l - 4), e->d_name);
    }
    closedir(d);
  }
  for (int i = 0; i < n; i++) {
    char p[PATH_MAX_LEN];
    snprintf(p, sizeof(p), "%s/%s", dir, found[i]);
    recover(p);
  }
  free(found);
}

}  // namespace cardfile
