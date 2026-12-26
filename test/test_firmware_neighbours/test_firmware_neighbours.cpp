#include "../firmware/FakeNode.h"
#include "../firmware/Walks.h"

#include "MyMesh.h"
#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"

extern UITask ui_task;

// Whom a repeater hears (ui-core/Neighbours.h), asked from this device: its
// answers a page at a time, put in either order, with ages that go on.

using namespace fw;

namespace {

const uint8_t NOT_KNOWN = 200;

Neighbours& N() { return ui_task.core().neighbours; }

std::string age(int i) { char b[12]; N().age(i, b, sizeof(b)); return b; }
std::string name(int i) { char b[40]; N().name(i, b, sizeof(b)); return b; }

class NeighboursOf : public ::testing::Test {
protected:
  FakeNode hill{ 410, "Hill" }, far{ 411, "Far" }, near{ 412, "Near" };
  int asked = 0;                       // the requests that reached it
  std::vector<uint8_t> last;           // the last one's body

  void SetUp() override {
    hill.advert(ADV_REPEATER, 49.55, 20.33);
    near.advert(ADV_REPEATER, 49.54, 20.11);
    pass(500);
    for (FakeNode* n : { &hill, &far, &near }) ASSERT_EQ(n->add(), RESP_OK);
    hears({ { far.key(), 45 * 60, -51 }, { near.key(), 90, 50 } }, 2);
  }
  void TearDown() override {
    pass(60000);                       // whatever is still waited for
    for (FakeNode* n : { &hill, &far, &near }) n->remove();
    N().setOrder(Neighbours::STRONGEST);
    pass(60000);
  }
  void answers(std::function<std::vector<uint8_t>(const std::vector<uint8_t>&)> f) {
    hill.asked = [this, f](const std::vector<uint8_t>& d) { asked++; last = d; return f(d); };
  }
  void hears(std::vector<Heard> of, int total) { answers(neighbourhood(of, total)); }
};

}  // namespace

TEST_F(NeighboursOf, StrongestFirstWithTheirAges) {
  N().ask(hill.key());
  EXPECT_EQ(N().state(), Neighbours::WAITING);
  N().ask(hill.key());                 // once is enough
  hill.serve();
  EXPECT_EQ(asked, 1);
  ASSERT_EQ(N().state(), Neighbours::DONE);
  ASSERT_EQ(N().count(), 2);
  EXPECT_FALSE(N().hasMore());
  EXPECT_EQ(name(0), "Near");
  EXPECT_EQ(name(1), "Far");
  EXPECT_EQ(N().at(0).snr_x4, 50);
  EXPECT_EQ(N().at(1).snr_x4, -51);
  EXPECT_EQ(age(0), "1m");
  EXPECT_EQ(age(1), "45m");
  pass(5 * 60000);                     // they go on by themselves
  EXPECT_EQ(age(0), "6m");
  EXPECT_EQ(age(1), "50m");
  float km;
  int deg;
  ASSERT_TRUE(N().where(0, km, deg));
  EXPECT_NEAR(km, 15.9, 0.2);
  EXPECT_NEAR(deg, 266, 3);
  EXPECT_FALSE(N().where(1, km, deg)) << "no position";
}

// Whichever millisecond the answer comes at.
TEST_F(NeighboursOf, JustHeard) {
  for (int i = 0; i < 4; i++) {
    N().ask(hill.key());
    hill.serve();
    ASSERT_EQ(N().count(), 2);
    EXPECT_EQ(age(0), "1m") << i;
    EXPECT_EQ(age(1), "45m") << i;
    pass(1, 1);
  }
}

TEST_F(NeighboursOf, APageAtATime) {
  hears({ { far.key(), 45 * 60, -51 }, { near.key(), 90, 50 } }, 40);
  N().ask(hill.key());
  hill.serve();
  ASSERT_EQ(N().count(), 14);
  EXPECT_TRUE(N().hasMore());
  EXPECT_EQ(N().left(), 26);
  const std::string first = age(1);    // 46 minutes, by the first page
  EXPECT_EQ(first, "46m");
  pass(3 * 60000);
  N().more();
  hill.serve();
  ASSERT_EQ(N().count(), 28);
  EXPECT_EQ(last[3], 14);
  EXPECT_EQ(age(1), "49m");
  N().more();
  hill.serve();
  ASSERT_EQ(N().count(), 40);
  EXPECT_FALSE(N().hasMore());
  EXPECT_EQ(name(39), "?E7E7E7E7");
  const int before = asked;
  N().more();                          // nothing more to ask
  // All here: put in order without asking again.
  N().setOrder(Neighbours::LATEST);
  hill.serve();
  EXPECT_EQ(asked, before);
  EXPECT_EQ(name(0), "Near");
  for (int i = 1; i < N().count(); i++) EXPECT_LE(N().at(i - 1).mins, N().at(i).mins) << i;
}

// One heard between two pages moves the others down: told twice, kept once.
TEST_F(NeighboursOf, NobodyTwice) {
  std::vector<Heard> of = { { near.key(), 90, 50 } };
  hears(of, 20);
  N().ask(hill.key());
  hill.serve();
  ASSERT_EQ(N().count(), 14);
  of.push_back({ far.key(), 5, 48 });
  answers([this, of](const std::vector<uint8_t>& d) {
    // The old 19 unknown ones, from the second on, with a new one before them.
    std::vector<uint8_t> r = neighbourhood({ of[0] }, 20)([&] { std::vector<uint8_t> e = d; e[3]--; return e; }());
    r[0] = 21;
    return r;
  });
  N().more();
  hill.serve();
  EXPECT_EQ(N().count(), 20);
  EXPECT_FALSE(N().hasMore());
  for (int i = 0; i < N().count(); i++)
    for (int j = 0; j < i; j++) EXPECT_NE(memcmp(N().at(i).key, N().at(j).key, 4), 0) << i << " " << j;
}

TEST_F(NeighboursOf, NoMoreThanItHolds) {
  hears({}, 60);
  N().ask(hill.key());
  hill.serve();
  for (int i = 0; i < 6; i++) { N().more(); hill.serve(); }
  EXPECT_EQ(N().count(), (int)Neighbours::MAX);
  EXPECT_EQ(N().left(), 0);
  EXPECT_FALSE(N().hasMore());
}

// The other order while the first is still on its way: that answer isn't it.
TEST_F(NeighboursOf, TheOrderChangedMeanwhile) {
  hears({ { far.key(), 5, -51 }, { near.key(), 90, 50 } }, 40);
  N().ask(hill.key());
  N().setOrder(Neighbours::LATEST);
  hill.serve(6000);
  ASSERT_EQ(N().state(), Neighbours::DONE);
  EXPECT_EQ(N().count(), 14);
  EXPECT_EQ(last[5], 0);
  EXPECT_EQ(name(0), "Far");
  EXPECT_EQ(age(0), "<1m");
}

TEST_F(NeighboursOf, NoAnswerThenOne) {
  hill.answer = false;
  N().ask(hill.key());
  hill.serve(60000);
  EXPECT_EQ(N().state(), Neighbours::NO_REPLY);
  EXPECT_EQ(N().count(), 0);
  hill.answer = true;
  N().ask(hill.key());
  hill.serve();
  EXPECT_EQ(N().count(), 2);
  // A page that never comes leaves those before it.
  hears({}, 40);
  N().ask(hill.key());
  hill.serve();
  hill.answer = false;
  N().more();
  hill.serve(60000);
  EXPECT_EQ(N().state(), Neighbours::NO_REPLY);
  EXPECT_EQ(N().count(), 14);
  EXPECT_TRUE(N().hasMore());
  hill.answer = true;
  N().more();
  hill.serve();
  EXPECT_EQ(N().count(), 28);
}

TEST_F(NeighboursOf, OddAnswers) {
  answers([](const std::vector<uint8_t>&) { return std::vector<uint8_t>{ 0, 0, 0, 0 }; });
  N().ask(hill.key());
  hill.serve();
  EXPECT_EQ(N().state(), Neighbours::DONE);
  EXPECT_EQ(N().count(), 0);
  EXPECT_FALSE(N().hasMore());
  // More told of than there is: only what came.
  answers([](const std::vector<uint8_t>&) {
    std::vector<uint8_t> r = { 200, 0, 200, 0 };
    r.insert(r.end(), { 1, 2, 3, 4, 60, 0, 0, 0, 8 });
    return r;
  });
  N().ask(hill.key());
  hill.serve();
  EXPECT_GE(N().count(), 1);
  EXPECT_LE(N().count(), 2) << "the cipher's zeroes at most";
  EXPECT_EQ(age(0), "1m");
  // Its clock set since: heard before 1970, or years ago.
  hears({ { near.key(), 0xFFFFFF00u, 50 }, { far.key(), 50u * 365 * 86400, 8 } }, 2);
  N().ask(hill.key());
  hill.serve();
  ASSERT_EQ(N().count(), 2);
  EXPECT_EQ(age(0), "?");
  EXPECT_EQ(age(1), "?");
}

TEST_F(NeighboursOf, NotAContact) {
  FakeNode none(NOT_KNOWN, "None");
  N().ask(none.key());
  EXPECT_EQ(N().state(), Neighbours::SEND_FAILED);
}

// Only a repeater keeps any.
TEST_F(NeighboursOf, ARoomHasNoSuchRow) {
  EXPECT_EQ(admin::rowCount(admin::TAB_ROUTING, ADV_TYPE_REPEATER), admin::rowCount(admin::TAB_ROUTING, ADV_TYPE_ROOM) + 1);
  EXPECT_EQ(admin::ROUTING_FIELDS[admin::rowCount(admin::TAB_ROUTING) - 1].kind, admin::K_NEIGHBOURS);
}

FIRMWARE_TEST_MAIN()
