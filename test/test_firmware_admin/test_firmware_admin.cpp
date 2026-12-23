#include "../firmware/FakeNode.h"

// Remote admin (ui-core/AdminSession.h) on the whole firmware
// (test/firmware/Harness.h), driven by the test hooks' "admin" as Tools >
// Admin drives it, against repeaters on the air (test/firmware/FakeNode.h)
// that decrypt the login and the commands and answer them: the saved
// password and when it's kept or dropped, each kind of field fetched,
// edited and set, actions, the custom command, and no answer.

using namespace fw;

enum { IDLE, NEED_PASSWORD, LOGGING_IN, READY, WAITING };   // AdminSession::State
enum { NONE, LOGGED_IN, NOT_ADMIN, LOGIN_FAILED, LOGIN_TIMEOUT, SEND_FAILED, REPLY, VALUE_READY, TEXT_READY,
       FETCH_FAILED, TIMEOUT };                              // AdminSession::Outcome
enum { SYSTEM, RADIO, ROUTING, ACTIONS };                    // admin::Tab

struct Status {
  int state = -1, outcome = -1;
  double value = 0, freq = 0, bw = 0;
  int sf = 0, cr = 0;
  std::string text, reply;
};
static std::ostream& operator<<(std::ostream& o, const Status& s) {
  return o << "state " << s.state << ", outcome " << s.outcome << ", value " << s.value << ", text \"" << s.text
           << "\", reply \"" << s.reply << "\"";
}

// "admin": the state, and the outcome taken (as the screen takes it).
static Status status() {
  const std::string r = hook("admin");
  Status s;
  sscanf(r.c_str(), "%d,%d,%lf,%lf,%lf,%d,%d", &s.state, &s.outcome, &s.value, &s.freq, &s.bw, &s.sf, &s.cr);
  const std::vector<std::string> parts = split(r, '|');
  if (parts.size() >= 3) { s.text = parts[1]; s.reply = parts[2]; }
  return s;
}
static std::string admin(const std::string& a) { return cli("admin " + a); }
static std::string run(int tab, int row) { return admin("run " + std::to_string(tab) + " " + std::to_string(row)); }

// The node answering while the device waits, until an outcome comes (or a
// minute of the device's time).
static Status outcome(FakeNode& node) {
  for (int t = 0; t < 300; t++) {
    node.serve(200);
    const Status s = status();
    if (s.outcome != NONE) return s;
  }
  return status();
}

// A session with `node`, logged in by typing its password.
static void loggedIn(FakeNode& node) {
  ASSERT_EQ(admin("start " + node.hex()), "OK");
  Status s = status();
  if (s.state == READY) return;
  if (s.state == NEED_PASSWORD) ASSERT_EQ(admin("login " + node.password), "OK");
  s = outcome(node);
  ASSERT_EQ(s.outcome, LOGGED_IN) << s;
  ASSERT_EQ(s.state, READY);
}

class Admin : public ::testing::Test {
protected:
  void TearDown() override { admin("end"); }
};

// ── login ─────────────────────────────────────────────────────────────────────

TEST_F(Admin, PasswordAskedOnceThenSaved) {
  FakeNode a(101, "Hill"), b(102, "Tower");
  ASSERT_EQ(a.add(), RESP_OK);
  ASSERT_EQ(b.add(), RESP_OK);
  ASSERT_EQ(admin("start " + a.hex()), "OK");
  EXPECT_EQ(status().state, NEED_PASSWORD) << "nothing saved for it yet";
  ASSERT_EQ(admin("login password"), "OK");
  EXPECT_EQ(status().state, LOGGING_IN);
  const Status s = outcome(a);
  EXPECT_EQ(s.outcome, LOGGED_IN) << s;
  EXPECT_EQ(s.state, READY);
  EXPECT_EQ(a.logins, std::vector<std::string>{ "password" }) << "the node decrypted the password typed";

  admin("end");
  ASSERT_EQ(admin("start " + a.hex()), "OK");
  EXPECT_EQ(status().state, READY) << "the node last logged into: no login again";
  EXPECT_EQ(a.logins.size(), 1u);

  loggedIn(b);   // another node in between
  admin("end");
  ASSERT_EQ(admin("start " + a.hex()), "OK");
  EXPECT_EQ(status().state, LOGGING_IN) << "logged in silently with the saved password";
  EXPECT_EQ(outcome(a).outcome, LOGGED_IN);
  EXPECT_EQ(a.logins, (std::vector<std::string>{ "password", "password" }));
  a.remove();
  b.remove();
}

// A wrong password gets no answer from a repeater: a timeout, which says
// nothing about the password, so a saved one is kept -- the node may be out
// of range.
TEST_F(Admin, NoAnswerKeepsTheSavedPassword) {
  FakeNode a(103, "Barn"), b(104, "Mill");
  a.add();
  b.add();
  loggedIn(a);
  loggedIn(b);
  admin("end");

  a.password = "changed";
  ASSERT_EQ(admin("start " + a.hex()), "OK");
  ASSERT_EQ(status().state, LOGGING_IN);
  Status s = outcome(a);
  EXPECT_EQ(s.outcome, LOGIN_TIMEOUT) << s;
  EXPECT_EQ(s.state, IDLE);
  ASSERT_EQ(admin("start " + a.hex()), "OK");
  EXPECT_EQ(status().state, LOGGING_IN) << "still tried: kept";
  EXPECT_EQ(outcome(a).outcome, LOGIN_TIMEOUT);
  EXPECT_EQ(a.logins.back(), "password");
  a.remove();
  b.remove();
}

TEST_F(Admin, GuestIsNotAdmin) {
  FakeNode g(105, "Guest only"), other(115, "Tower");
  g.add();
  other.add();
  g.permissions = 0;   // PERM_ACL_GUEST
  ASSERT_EQ(admin("start " + g.hex()), "OK");
  ASSERT_EQ(admin("login password"), "OK");
  Status s = outcome(g);
  EXPECT_EQ(s.outcome, NOT_ADMIN) << s;
  EXPECT_EQ(s.state, IDLE);
  EXPECT_NE(run(SYSTEM, 0), "OK") << "no session";
  ASSERT_EQ(admin("start " + g.hex()), "OK");
  EXPECT_EQ(status().state, NEED_PASSWORD) << "only an admin login is saved";

  // Saved as an admin, then made read-write: not admin, but the password is
  // right -- kept, retyping it wouldn't help.
  g.permissions = 3;
  admin("login password");
  ASSERT_EQ(outcome(g).outcome, LOGGED_IN);
  loggedIn(other);
  admin("end");
  g.permissions = 2;
  ASSERT_EQ(admin("start " + g.hex()), "OK");
  ASSERT_EQ(status().state, LOGGING_IN);
  EXPECT_EQ(outcome(g).outcome, NOT_ADMIN);
  ASSERT_EQ(admin("start " + g.hex()), "OK");
  EXPECT_EQ(status().state, LOGGING_IN) << "kept";
  g.remove();
  other.remove();
}

// ── fields ────────────────────────────────────────────────────────────────────

TEST_F(Admin, TextFieldFetchedEditedSet) {
  FakeNode n(106, "Hill");
  n.add();
  n.on("get name", "> Hill top\r\n");
  n.on("set name Hill summit", "OK");
  loggedIn(n);
  ASSERT_EQ(run(SYSTEM, 0), "OK");
  EXPECT_EQ(status().state, WAITING);
  Status s = outcome(n);
  EXPECT_EQ(s.outcome, TEXT_READY) << s;
  EXPECT_EQ(s.text, "Hill top") << "without \"> \" and the line end";
  ASSERT_EQ(admin("set Hill summit"), "OK");
  s = outcome(n);
  EXPECT_EQ(s.outcome, REPLY) << s;
  EXPECT_EQ(s.reply, "OK");
  EXPECT_EQ(n.commands, (std::vector<std::string>{ "get name", "set name Hill summit" }));
  n.remove();
}

TEST_F(Admin, NumberClampedAndStepped) {
  FakeNode n(107, "Hill");
  n.add();
  n.on("get advert.interval", "> 300");   // set another way, past the row's 240
  loggedIn(n);
  ASSERT_EQ(run(ROUTING, 1), "OK");
  Status s = outcome(n);
  ASSERT_EQ(s.outcome, VALUE_READY) << s;
  EXPECT_EQ(s.value, 240) << "clamped, so a step from it isn't refused";
  admin("step 1");
  EXPECT_EQ(status().value, 240) << "past the top";
  admin("step -1");
  admin("step -1");
  EXPECT_EQ(status().value, 236) << "steps of 2";
  ASSERT_EQ(admin("send"), "OK");
  outcome(n);
  EXPECT_EQ(n.commands.back(), "set advert.interval 236");
  n.remove();
}

TEST_F(Admin, OnOff) {
  FakeNode n(108, "Hill");
  n.add();
  n.on("get repeat", "> on");
  loggedIn(n);
  ASSERT_EQ(run(ROUTING, 0), "OK");
  ASSERT_EQ(outcome(n).outcome, VALUE_READY);
  EXPECT_EQ(status().value, 1);
  admin("step 1");
  ASSERT_EQ(admin("send"), "OK");
  outcome(n);
  EXPECT_EQ(n.commands.back(), "set repeat off");
  n.remove();
}

TEST_F(Admin, RadioTuple) {
  FakeNode n(109, "Hill");
  n.add();
  n.on("get radio", "> 869.618,62.5,8,8");
  loggedIn(n);
  ASSERT_EQ(run(RADIO, 2), "OK");   // spreading factor: the whole tuple fetched
  const Status s = outcome(n);
  ASSERT_EQ(s.outcome, VALUE_READY) << s;
  EXPECT_NEAR(s.freq, 869.618, 1e-3);
  EXPECT_NEAR(s.bw, 62.5, 1e-3);
  EXPECT_EQ(s.sf, 8);
  EXPECT_EQ(s.cr, 8);
  ASSERT_EQ(admin("send"), "OK");
  outcome(n);
  EXPECT_EQ(n.commands.back(), "set radio 869.618,62.500,8,8") << "re-sent whole";

  n.on("get radio", "> 869.618");   // not a tuple
  ASSERT_EQ(run(RADIO, 0), "OK");
  EXPECT_EQ(outcome(n).outcome, FETCH_FAILED);
  n.remove();
}

// The admin password is set-only, and the device keeps the new one it echoes.
TEST_F(Admin, NewPasswordSavedFromTheEcho) {
  FakeNode n(110, "Hill"), other(111, "Tower");
  n.add();
  other.add();
  n.handler = [&](const std::string& cmd) {
    if (cmd.rfind("password ", 0) == 0) { n.password = cmd.substr(9); return "password now: " + n.password + "\n"; }
    return std::string("Unknown command");
  };
  loggedIn(n);
  ASSERT_EQ(run(SYSTEM, 2), "OK");
  Status s = status();
  EXPECT_EQ(s.outcome, TEXT_READY) << "nothing fetched for a set-only row";
  EXPECT_EQ(s.text, "");
  EXPECT_TRUE(n.commands.empty());
  ASSERT_EQ(admin("set n3w-pass"), "OK");
  s = outcome(n);
  EXPECT_EQ(s.outcome, REPLY) << s;
  EXPECT_EQ(n.password, "n3w-pass");

  loggedIn(other);
  admin("end");
  ASSERT_EQ(admin("start " + n.hex()), "OK");
  ASSERT_EQ(status().state, LOGGING_IN);
  EXPECT_EQ(outcome(n).outcome, LOGGED_IN);
  EXPECT_EQ(n.logins.back(), "n3w-pass") << "the saved one followed the change";
  n.remove();
  other.remove();
}

TEST_F(Admin, ActionsAndTheCustomCommand) {
  FakeNode n(112, "Hill");
  n.add();
  n.on("advert", "OK - Advert sent");
  n.on("ver", "v1.13.0 (Build: 1 Jan 2026)");
  loggedIn(n);
  ASSERT_EQ(run(ACTIONS, 0), "OK");
  Status s = outcome(n);
  EXPECT_EQ(s.outcome, REPLY) << s;
  EXPECT_EQ(s.reply, "OK - Advert sent");

  ASSERT_EQ(run(ACTIONS, 5), "OK");
  s = status();
  EXPECT_EQ(s.outcome, TEXT_READY);
  EXPECT_EQ(s.text, "");
  ASSERT_EQ(admin("set ver"), "OK");
  EXPECT_EQ(outcome(n).reply, "v1.13.0 (Build: 1 Jan 2026)");
  ASSERT_EQ(run(ACTIONS, 5), "OK");
  EXPECT_EQ(status().text, "ver") << "the last custom command, to edit";
  EXPECT_NE(admin("set "), "OK") << "nothing to send";
  EXPECT_EQ(n.commands, (std::vector<std::string>{ "advert", "ver" }));
  n.remove();
}

TEST_F(Admin, TooLongForOneMessage) {
  FakeNode n(113, "Hill");
  n.add();
  n.on("get owner.info", "> ");
  loggedIn(n);
  ASSERT_EQ(run(SYSTEM, 1), "OK");
  ASSERT_EQ(outcome(n).outcome, TEXT_READY);
  EXPECT_NE(admin("set " + std::string(160, 'x')), "OK");
  EXPECT_EQ(status().outcome, SEND_FAILED) << "refused, not cut";
  EXPECT_EQ(n.commands.size(), 1u);
  n.remove();
}

// A reply that comes after its command was given up isn't the next one's.
TEST_F(Admin, ALateReplyIsNotTheNextCommands) {
  FakeNode n(116, "Hill");
  n.add();
  n.on("get flood.max", "> 7");
  n.on("get advert.interval", "> 60");
  loggedIn(n);
  n.answer = false;
  ASSERT_EQ(run(ROUTING, 1), "OK");
  EXPECT_EQ(outcome(n).outcome, FETCH_FAILED);
  const std::string late = n.last_tag;
  ASSERT_EQ(late.size(), 3u);

  n.answer = true;
  n.force_tag = late;
  n.on("get flood.max", "> 60");   // as the first one's, late
  ASSERT_EQ(run(ROUTING, 3), "OK");
  EXPECT_EQ(outcome(n).outcome, FETCH_FAILED) << "not taken";

  n.force_tag.clear();
  n.on("get flood.max", "> 7");
  ASSERT_EQ(run(ROUTING, 3), "OK");
  ASSERT_EQ(outcome(n).outcome, VALUE_READY);
  EXPECT_EQ(status().value, 7);
  n.remove();
}

// An error to a read is shown, not taken for "off", 0 or the text to edit.
TEST_F(Admin, AnErrorIsNoValue) {
  FakeNode n(117, "Hill");
  n.add();
  loggedIn(n);
  for (const auto& f : { std::pair<int, int>{ ROUTING, 0 }, { ROUTING, 1 }, { SYSTEM, 1 }, { RADIO, 0 } }) {
    ASSERT_EQ(run(f.first, f.second), "OK");
    const Status s = outcome(n);
    EXPECT_EQ(s.outcome, REPLY) << s;
    EXPECT_EQ(s.reply, "Unknown command");
  }
  n.on("get repeat", "> ?");
  ASSERT_EQ(run(ROUTING, 0), "OK");
  EXPECT_EQ(outcome(n).outcome, FETCH_FAILED);
  n.remove();
}

// ── no answer ─────────────────────────────────────────────────────────────────

TEST_F(Admin, NoAnswer) {
  FakeNode n(114, "Hill");
  n.add();
  loggedIn(n);
  n.answer = false;
  ASSERT_EQ(run(ACTIONS, 2), "OK");
  EXPECT_EQ(outcome(n).outcome, TIMEOUT);
  EXPECT_EQ(status().state, READY) << "the session goes on";
  ASSERT_EQ(run(SYSTEM, 0), "OK");
  Status s = outcome(n);
  EXPECT_EQ(s.outcome, TEXT_READY) << "a text with no answer is set blind";
  EXPECT_EQ(s.text, "");
  ASSERT_EQ(run(ROUTING, 3), "OK");
  EXPECT_EQ(outcome(n).outcome, FETCH_FAILED);

  ASSERT_EQ(run(SYSTEM, 1), "OK");
  ASSERT_EQ(admin("cancel"), "OK");
  s = status();
  EXPECT_EQ(s.outcome, TEXT_READY) << "given up: the editor, blank";
  EXPECT_EQ(s.state, READY);

  // A reply after giving up isn't taken for the next command.
  n.answer = true;
  n.on("get owner.info", "> late");
  ASSERT_EQ(run(SYSTEM, 1), "OK");
  admin("cancel");
  status();
  n.serve(3000);
  EXPECT_EQ(status().outcome, NONE);
  n.remove();
}

FIRMWARE_TEST_MAIN()
