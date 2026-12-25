#pragma once
// Base map layers (Map tools > Map): the tile servers the map can show, each
// in a folder of its own on the card -- its downloaded areas, its job, its
// attribution -- and its live tiles in a folder of their own under LIVE_ROOT
// (LiveCache.h; one size limit for them all). Topo is the original layout:
// /sdcard/maps and the top of /sdcard/maps-live.
//
// The list is the card's /sdcard/layers.txt (LAYERS_FILE), written with the
// built-in layers below the first time the card is there, so it can be
// changed, reordered or added to without building the firmware:
//
//   [Topo]
//   url = https://a.tile.opentopomap.org/{z}/{x}/{y}.png
//   folder = maps
//   attribution = © OpenStreetMap contributors, SRTM | © OpenTopoMap (CC-BY-SA)
//   maxzoom = 17
//
// url is the one key needed ({z} {x} {y}; {-y} for a TMS server, {s} for a
// subdomain: a). folder is under /sdcard, "maps" or "maps-<something>"
// (default: maps-<the name>); its live tiles go to /sdcard/maps-live/<something>.
// A layer that can't be read is left out; none at all: the built-in ones.
// <root>/source.txt still names another server for its folder (TileDownloader.h).
//
// Tiles keep the .png name whatever the server sends: the Esri layers are
// JPEG (all but Topo), told apart by their first bytes when decoded (TileProvider.h).
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp only (after LvglPort.h).

#include "../SdRoot.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "../../TextFit.h"

namespace mapview {

static const char* const LAYERS_FILE = SD_ROOT "/layers.txt";
static const int MAX_LAYERS = 12;

struct MapLayer {
  char   name[24];    // in Map tools
  char   root[48];    // downloaded areas
  char   live[56];    // live tiles (LIVE_ROOT or a folder in it)
  char   url[256];    // {z} {x} {y}: long enough for an API key
  char   attr[128];
  int8_t zmax;        // the server's last zoom level
};

struct BuiltinLayer { const char* name; const char* folder; const char* url; const char* attr; int8_t zmax; };
static const BuiltinLayer BUILTIN[] = {
  { "Topo", "maps", "https://a.tile.opentopomap.org/{z}/{x}/{y}.png",
    "\xC2\xA9 OpenStreetMap contributors, SRTM | \xC2\xA9 OpenTopoMap (CC-BY-SA)", 17 },
  // Monochrome: Esri's grey canvases (CARTO's Positron / Dark Matter now want
  // an API key). Nothing past z16: the server answers "Map data not yet available".
  { "Light", "maps-light",
    "https://server.arcgisonline.com/ArcGIS/rest/services/Canvas/World_Light_Gray_Base/MapServer/tile/{z}/{y}/{x}",
    "\xC2\xA9 Esri, HERE, Garmin, \xC2\xA9 OpenStreetMap contributors", 16 },
  { "Dark", "maps-dark",
    "https://server.arcgisonline.com/ArcGIS/rest/services/Canvas/World_Dark_Gray_Base/MapServer/tile/{z}/{y}/{x}",
    "\xC2\xA9 Esri, HERE, Garmin, \xC2\xA9 OpenStreetMap contributors", 16 },
  { "Satellite", "maps-sat",
    "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}",
    "Imagery \xC2\xA9 Esri, Maxar, Earthstar Geographics", 19 },
  { "Esri Topo", "maps-esritopo",
    "https://server.arcgisonline.com/ArcGIS/rest/services/World_Topo_Map/MapServer/tile/{z}/{y}/{x}",
    "\xC2\xA9 Esri, HERE, Garmin, \xC2\xA9 OpenStreetMap contributors", 19 },
};
static const int BUILTIN_COUNT = sizeof(BUILTIN) / sizeof(BUILTIN[0]);

static PSRAM_BSS MapLayer s_layers[MAX_LAYERS];
static int  s_layer_count = 0;
static bool s_layers_read = false;            // from the card (or the built-in ones, written to it)
static PSRAM_BSS char s_layer_opts[MAX_LAYERS * 24];
static uint8_t s_layer = 0;   // the one shown (lvport::mapLayer())

namespace layers {

// folder: "maps" or "maps-<a-z 0-9 _ ->", not one the map keeps other things in.
static bool folderOk(const char* f) {
  if (strcmp(f, "maps") != 0 && strncmp(f, "maps-", 5) != 0) return false;
  if (!f[5] && f[4]) return false;   // "maps-" alone
  if (!strcmp(f, "maps-live") || !strcmp(f, "maps-trails")) return false;
  for (const char* p = f; *p; p++)
    if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_') return false;
  return strlen(f) < sizeof(MapLayer::root) - 8;
}

// Folders from what the file says: "maps" as Topo always was, the rest by its name.
static void setFolder(MapLayer& L, const char* f) {
  snprintf(L.root, sizeof(L.root), SD_ROOT "/%s", f);
  if (!strcmp(f, "maps")) snprintf(L.live, sizeof(L.live), SD_ROOT "/maps-live");
  else snprintf(L.live, sizeof(L.live), SD_ROOT "/maps-live/%s", f + 5);
}

static bool urlOk(const char* u) {
  return (!strncmp(u, "https://", 8) || !strncmp(u, "http://", 7)) && strstr(u, "{z}") && strstr(u, "{x}") &&
         (strstr(u, "{y}") || strstr(u, "{-y}"));
}

// A layer the file named, checked: false leaves it out.
static bool finish(MapLayer& L, const char* folder) {
  if (!L.name[0] || !urlOk(L.url)) return false;
  char def[40];
  if (!folder[0]) {   // maps-<the name>, lower case, other characters as '-'
    size_t o = snprintf(def, sizeof(def), "maps-");
    for (const char* p = L.name; *p && o < 28; p++)
      def[o++] = isalnum((unsigned char)*p) ? (char)tolower((unsigned char)*p) : '-';
    def[o] = '\0';
    folder = def;
  }
  if (!folderOk(folder)) return false;
  setFolder(L, folder);
  for (int i = 0; i < s_layer_count; i++)
    if (!strcmp(s_layers[i].root, L.root)) return false;   // two layers in one folder
  if (L.zmax < 1 || L.zmax > 22) L.zmax = strstr(L.url, "opentopomap.org") ? 17 : 19;
  return true;
}

static void trim(char* s) {
  char* b = s;
  while (*b == ' ' || *b == '\t') b++;
  size_t n = strlen(b);
  while (n && (b[n - 1] == '\n' || b[n - 1] == '\r' || b[n - 1] == ' ' || b[n - 1] == '\t')) b[--n] = '\0';
  memmove(s, b, n + 1);
}

static void useBuiltin() {
  s_layer_count = 0;
  for (int i = 0; i < BUILTIN_COUNT; i++) {
    MapLayer& L = s_layers[s_layer_count++];
    const BuiltinLayer& B = BUILTIN[i];
    textfit::copy(L.name, sizeof(L.name), B.name);
    snprintf(L.url, sizeof(L.url), "%s", B.url);
    snprintf(L.attr, sizeof(L.attr), "%s", B.attr);
    L.zmax = B.zmax;
    setFolder(L, B.folder);
  }
}

static void writeTemplate(const char* path) {
  FILE* f = fopen(path, "w");
  if (!f) return;
  fputs("# Map layers: Map tools > Map lists them in this order (at most 12).\n"
        "# [Name] starts one, then:\n"
        "#   url = the tile server, with {z} {x} {y} ({-y} for TMS, {s} = a)   (needed)\n"
        "#   folder = its folder on the card: maps or maps-<something>   (default maps-<name>)\n"
        "#   attribution = shown behind the (c) on the map\n"
        "#   maxzoom = the server's last zoom level   (default 19)\n"
        "# Tiles: 256 x 256, Web Mercator, PNG or JPEG. Delete this file for the list as it came.\n", f);
  for (int i = 0; i < BUILTIN_COUNT; i++) {
    const BuiltinLayer& B = BUILTIN[i];
    fprintf(f, "\n[%s]\nurl = %s\nfolder = %s\nattribution = %s\nmaxzoom = %d\n", B.name, B.url, B.folder, B.attr, B.zmax);
  }
  fclose(f);
}

// The layers of the file at path; false when it isn't there.
static bool readFile(const char* path) {
  FILE* f = fopen(path, "r");
  if (!f) return false;
  s_layer_count = 0;
  MapLayer cur;
  char folder[40] = "";
  bool open = false;
  char line[320];
  bool first = true;
  auto endLayer = [&]() {
    if (open && s_layer_count < MAX_LAYERS && finish(cur, folder)) s_layers[s_layer_count++] = cur;
    open = false;
  };
  while (fgets(line, sizeof(line), f)) {
    if (first && (uint8_t)line[0] == 0xEF && (uint8_t)line[1] == 0xBB && (uint8_t)line[2] == 0xBF)
      memmove(line, line + 3, strlen(line + 3) + 1);   // a UTF-8 BOM, as Windows' Notepad saves
    first = false;
    trim(line);
    if (!line[0] || line[0] == '#' || line[0] == ';') continue;
    if (line[0] == '[') {
      endLayer();
      char* e = strchr(line, ']');
      if (!e) continue;
      *e = '\0';
      memset(&cur, 0, sizeof(cur));
      textfit::copy(cur.name, sizeof(cur.name), line + 1);
      trim(cur.name);
      folder[0] = '\0';
      open = true;
      continue;
    }
    char* eq = strchr(line, '=');
    if (!open || !eq) continue;
    *eq = '\0';
    char* key = line;
    char* val = eq + 1;
    trim(key);
    trim(val);
    if (!strcmp(key, "url")) snprintf(cur.url, sizeof(cur.url), "%s", val);
    else if (!strcmp(key, "folder")) {
      if (!strncmp(val, "/sdcard/", 8)) val += 8;
      while (*val == '/') val++;
      snprintf(folder, sizeof(folder), "%s", val);
    } else if (!strcmp(key, "attribution")) textfit::copy(cur.attr, sizeof(cur.attr), val);   // on a whole character
    else if (!strcmp(key, "maxzoom")) cur.zmax = (int8_t)atoi(val);
  }
  endLayer();
  fclose(f);
  return true;
}

static void makeOpts() {
  size_t o = 0;
  s_layer_opts[0] = '\0';
  for (int i = 0; i < s_layer_count; i++)
    o += textfit::fmt(s_layer_opts + o, sizeof(s_layer_opts) - o, "%s%s", i ? "\n" : "", s_layers[i].name);
}

// Read once the card is there; till then the built-in list.
static void ensure() {
  if (s_layers_read) return;
  if (!s_layer_count) { useBuiltin(); makeOpts(); }
  if (!lvport::mountStorage()) return;
  s_layers_read = true;
  if (!readFile(LAYERS_FILE)) { useBuiltin(); writeTemplate(LAYERS_FILE); }
  else if (!s_layer_count) useBuiltin();   // nothing in it could be read
  makeOpts();
  if (s_layer >= s_layer_count) s_layer = 0;
}

}  // namespace layers

static int layerCount() { layers::ensure(); return s_layer_count; }
static const char* layerOpts() { layers::ensure(); return s_layer_opts; }
static const MapLayer& layer(int i = -1) {
  layers::ensure();
  return s_layers[i < 0 || i >= s_layer_count ? s_layer : i];
}

}  // namespace mapview
