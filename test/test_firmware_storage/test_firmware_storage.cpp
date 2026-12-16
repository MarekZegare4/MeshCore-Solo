#include "../firmware/Routes.h"

#include "MyMesh.h"

// The bulk files' room (DataStore::bulkRoom(), StorageMap.h) on the whole
// firmware: the sim's filesystem made small (SimFS::capacity()), a route and a
// saved trail refused once what's left is held for the contacts, channels,
// blobs and settings; taken again with room. The message log's side is in
// test/test_history_log, the numbers on littlefs in test/test_storage_budget.

using namespace fw;

extern MyMesh the_mesh;

static const uint32_t ROOMY = 16u << 20;

// The flash made another size: DataStore keeps the room it counted, which no
// firmware's flash changing under it would need counted again.
static void capacity(uint32_t bytes) {
  DataStore* ds = the_mesh.getDataStore();
  SimFS::capacity() = bytes;
  ds->bulkFreed(ds->getBulkFS());
}

// The filesystem cut to what its files take now, plus extra bytes.
static void squeeze(uint32_t extra) {
  DataStore* ds = the_mesh.getDataStore();
  capacity(ROOMY);
  capacity(ds->getBulkFS()->usedBytes() + extra);
}

static std::vector<std::pair<double, double>> legs(int n) {
  std::vector<std::pair<double, double>> v;
  for (int i = 0; i < n; i++) v.push_back({ i * 20.0, (i % 2) * 10.0 });
  return v;
}

TEST(Storage, TheKeptFilesMostIsHeldFromBulkOnes) {
  DataStore* ds = the_mesh.getDataStore();
  capacity(ROOMY);
  const uint32_t roomy = ds->bulkRoom(ds->getBulkFS());
  EXPECT_GT(roomy, ROOMY / 2);
  squeeze(64 * 1024);
  EXPECT_LT(ds->bulkRoom(ds->getBulkFS()), 64u * 1024) << "nothing held for the contacts and settings";
  capacity(4096);   // smaller than what's there
  EXPECT_EQ(ds->bulkRoom(ds->getBulkFS()), 0u);
  capacity(ROOMY);
}

TEST(Storage, ARouteWithoutRoomIsRefused) {
  squeeze(0);
  EXPECT_EQ(sendRoute(legs(50), "no room"), -1);
  capacity(ROOMY);
  const int slot = sendRoute(legs(50), "room");
  ASSERT_GE(slot, 0);
  ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot });
}

TEST(Storage, ATrailWithoutRoomIsRefused) {
  enum { FILE_OK = 0, FILE_NO_ROOM = 4 };
  hook("trail clear");
  hook("trail on");
  for (int i = 0; i < 6; i++) {
    hook("fakegps 49.25" + std::to_string(i) + ",19.95");
    pass(3000, 500);
  }
  hook("trail off");
  EXPECT_NE(hook("trail"), "0,0") << "no points recorded";
  squeeze(0);
  EXPECT_EQ(hook("trail save"), std::to_string(FILE_NO_ROOM));
  capacity(ROOMY);
  EXPECT_EQ(hook("trail save"), std::to_string(FILE_OK));
  EXPECT_EQ(hook("trail load"), std::to_string(FILE_OK));
  hook("fakegps off");
  hook("trail clear");
}

FIRMWARE_TEST_MAIN()
