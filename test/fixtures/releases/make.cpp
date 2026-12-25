// Writes a device's files as a released firmware left them, for
// test_firmware_update. Not a test: it takes the place of variants/sim/sim_main.cpp
// in a checkout of the release's tag, and make.sh runs it (see there).
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#define private public
#define protected public
#include "MyMesh.h"
#include "Waypoint.h"
#undef private
#undef protected

void setup();
void loop();

// The time zone was whole hours until 2.4.
template <typename P> auto setZone(P& p, int hours) -> decltype(p.tz_offset_min, void()) { p.tz_offset_min = hours * 60; }
template <typename P> auto setZone(P& p, int hours) -> decltype(p.tz_offset_hours, void()) { p.tz_offset_hours = hours; }
extern MyMesh the_mesh;

int main() {
  setup();
  for (int i = 0; i < 20; i++) loop();
  NodePrefs& p = *the_mesh.getNodePrefs();

  for (int i = 0; i < 30; i++) {   // more than one file of 25 (2.5.1's layout)
    ContactInfo c;
    memset((void*)&c, 0, sizeof(c));
    for (int b = 0; b < 32; b++) c.id.pub_key[b] = b ? (uint8_t)(0x40 + b) : (uint8_t)(0x30 + i);
    snprintf(c.name, sizeof(c.name), i == 0 ? "Zażółć" : "Contact %d", i);
    c.type = i % 3 == 0 ? ADV_TYPE_REPEATER : ADV_TYPE_CHAT;
    c.flags = i == 1;                    // a favourite
    c.out_path_len = i == 2 ? 2 : OUT_PATH_UNKNOWN;
    c.out_path[0] = 0x11; c.out_path[1] = 0x22;
    c.gps_lat = 49250000 + i; c.gps_lon = -19950000 - i;
    c.last_advert_timestamp = 1780000000u + i;
    c.lastmod = 1780000100u + i;
    the_mesh.addContact(c);
  }
  the_mesh.saveContacts();

  ChannelDetails ch;
  memset((void*)&ch, 0, sizeof(ch));
  strcpy(ch.name, "#góry");
  memset(ch.channel.secret, 0x5A, 16);
  the_mesh.setChannel(3, ch);            // a gap before it
  the_mesh.saveChannels();

  strcpy(p.node_name, "Węzeł");
  p.freq = 869.618f; p.bw = 62.5f; p.sf = 8; p.cr = 8; p.tx_power_dbm = 14;
  p.ble_pin = 654321;
  setZone(p, -3);
  p.display_brightness = 1;
  p.bot_enabled = 1;
  strcpy(p.bot_trigger, "hej");
  strcpy(p.custom_msgs[2], "Wracam o {time}");
  the_mesh.addScope("hills");
  the_mesh.addScope("city");
  the_mesh.setChannelScope(3, 2);
  the_mesh.setDefaultScope(1);
  the_mesh.savePrefs();

  uint8_t key[32], blob[120];   // an advert as heard, by its key
  memset(key, 0x77, sizeof(key));
  for (int i = 0; i < 120; i++) blob[i] = (uint8_t)(i * 3);
  the_mesh._store->putBlobByKey(key, sizeof(key), blob, sizeof(blob));

  WaypointStore w;
  w.add(50061000, 19937000, 1780000000u, "Camp");
  SimFS fs("./sim_data");
  File f = fs.open("/waypoints", "w", true);
  w.writeTo(f);
  f.close();
  fflush(stdout);
  _Exit(0);
}
