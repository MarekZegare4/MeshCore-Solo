// Map layers from the card's layers.txt (ui-lvgl/map/MapLayers.h): the
// template it writes reads back as the built-in list, a layer added by hand
// is listed with its folders, and what can't be used is left out.

#include <gtest/gtest.h>
#include <string>
#include <unistd.h>

#define PSRAM_BSS
namespace lvport { static bool s_card = true; static bool mountStorage() { return s_card; } }
#include "../../examples/companion_radio/ui-lvgl/map/MapLayers.h"

using namespace mapview;

namespace {

std::string tmpPath() {
  char p[] = "/tmp/layersXXXXXX";
  int fd = mkstemp(p);
  close(fd);
  return p;
}

void put(const std::string& path, const std::string& text) {
  FILE* f = fopen(path.c_str(), "w");
  fputs(text.c_str(), f);
  fclose(f);
}

bool read(const std::string& path) {
  s_layer_count = 0;
  return layers::readFile(path.c_str());
}

}  // namespace

TEST(MapLayers, TheTemplateReadsBackAsTheBuiltinList) {
  const std::string p = tmpPath();
  layers::writeTemplate(p.c_str());
  ASSERT_TRUE(read(p));
  ASSERT_EQ(s_layer_count, BUILTIN_COUNT);
  for (int i = 0; i < BUILTIN_COUNT; i++) {
    EXPECT_STREQ(s_layers[i].name, BUILTIN[i].name);
    EXPECT_STREQ(s_layers[i].url, BUILTIN[i].url);
    EXPECT_STREQ(s_layers[i].attr, BUILTIN[i].attr);
    EXPECT_EQ(s_layers[i].zmax, BUILTIN[i].zmax);
  }
  EXPECT_STREQ(s_layers[0].root, "/sdcard/maps");
  EXPECT_STREQ(s_layers[0].live, "/sdcard/maps-live");   // Topo's live tiles where they always were
  EXPECT_STREQ(s_layers[3].root, "/sdcard/maps-sat");
  EXPECT_STREQ(s_layers[3].live, "/sdcard/maps-live/sat");
  unlink(p.c_str());
}

TEST(MapLayers, ALayerAddedByHandIsListed) {
  const std::string p = tmpPath();
  put(p, "\xEF\xBB\xBF# mine\r\n"
         "[Wikimedia]\r\n"
         "url = https://maps.wikimedia.org/osm-intl/{z}/{x}/{y}.png\r\n"
         "\r\n"
         "[TMS]\n"
         "  url=https://example.org/{z}/{x}/{-y}.png  \n"
         "folder = /sdcard/maps-tms\n"
         "maxzoom = 14\n"
         "attribution = \xC2\xA9 Someone\n");
  ASSERT_TRUE(read(p));
  ASSERT_EQ(s_layer_count, 2);
  EXPECT_STREQ(s_layers[0].name, "Wikimedia");
  EXPECT_STREQ(s_layers[0].root, "/sdcard/maps-wikimedia");   // its name, by default
  EXPECT_STREQ(s_layers[0].live, "/sdcard/maps-live/wikimedia");
  EXPECT_EQ(s_layers[0].zmax, 19);
  EXPECT_STREQ(s_layers[1].url, "https://example.org/{z}/{x}/{-y}.png");
  EXPECT_STREQ(s_layers[1].root, "/sdcard/maps-tms");
  EXPECT_EQ(s_layers[1].zmax, 14);
  EXPECT_STREQ(s_layers[1].attr, "\xC2\xA9 Someone");
  layers::makeOpts();
  EXPECT_STREQ(s_layer_opts, "Wikimedia\nTMS");
  unlink(p.c_str());
}

TEST(MapLayers, WhatCantBeUsedIsLeftOut) {
  const std::string p = tmpPath();
  put(p, "[No url]\nfolder = maps-x\n"
         "[Not a template]\nurl = https://example.org/tile.png\n"
         "[Live folder]\nurl = https://a.org/{z}/{x}/{y}.png\nfolder = maps-live\n"
         "[Elsewhere]\nurl = https://a.org/{z}/{x}/{y}.png\nfolder = meshcore\n"
         "[Good]\nurl = https://a.org/{z}/{x}/{y}.png\nfolder = maps-good\n"
         "[Same folder]\nurl = https://b.org/{z}/{x}/{y}.png\nfolder = maps-good\n"
         "url = https://c.org/{z}/{x}/{y}.png\n");   // before any [name]: nobody's
  ASSERT_TRUE(read(p));
  ASSERT_EQ(s_layer_count, 1);
  EXPECT_STREQ(s_layers[0].name, "Good");
  unlink(p.c_str());
}

TEST(MapLayers, NoFileNoList) {
  EXPECT_FALSE(read("/tmp/no-such-layers-file.txt"));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
