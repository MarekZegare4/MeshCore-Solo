#pragma once
// A node on the air for the native firmware tests (Harness.h): a real key
// pair, so it decrypts what the device sends it and answers as a repeater
// does (examples/simple_repeater/MyMesh.cpp) -- a login (ANON_REQ ->
// RESPONSE), CLI commands (TXT_MSG, TXT_TYPE_CLI_DATA, both ways) and a
// path discovery (a flooded telemetry REQ, answered with a PATH return: the
// way the flood came, `route`, and the reply flooded back by `back`). Its
// answers are heard straight, zero hops; a path return as if relayed by `back`.
//
//   FakeNode node(7, "Hill");            // keys from seed 7
//   node.add();                          // a contact, as the app adds one
//   node.password = "pw";  node.on("get name", "> Hill");
//   node.dm("hello");  node.texts;       // plain messages, both ways
//   node.serve();                        // the device's packets to it answered
//   node.request({ 3, 0 });  node.serve();  node.responses;   // the other way round

#include "Harness.h"

#include <algorithm>
#include <Identity.h>
#include <Packet.h>
#include <Utils.h>
#include <helpers/TxtDataHelpers.h>
#include <helpers/AdvertDataHelpers.h>

#include <functional>
#include <map>

namespace fw {

class FakeNode {
public:
  // The login it takes: answered with these permissions (PERM_ACL_*); a
  // wrong password is silence, as a repeater's.
  std::string password = "password";
  uint8_t permissions = 3;   // PERM_ACL_ADMIN
  uint8_t keep_alive = 0;    // in 16 s, told with the login: the device keeps a connection to it
  bool answer = true;        // false: hears, never answers
  std::map<std::string, std::string> replies;    // a command's reply; else "Unknown command"
  std::string last_tag, force_tag;   // the last command's "xx|"; one to answer with instead (a late reply)
  std::vector<std::string> commands;              // the commands it got, in order
  std::vector<std::string> texts;                 // the plain messages it got, in order
  std::vector<std::string> logins;                // the passwords tried
  bool acks = false;                              // a plain message acknowledged, as a companion does
  std::function<std::string(const std::string&)> handler;   // in place of `replies` when set
  // A path discovery's answer: the repeaters' hashes (hash_size bytes each)
  // the flood came to it by, from the device on, and those its reply came
  // back by, from this node on (as the reply's own path grows).
  std::vector<uint8_t> route, back;
  uint8_t hash_size = 1;
  int discoveries = 0;                            // the discovery floods it got
  // Any request (its body, after the tag) answered with these bytes, under
  // `answer_tag` when set; before the discovery above.
  std::function<std::vector<uint8_t>(const std::vector<uint8_t>&)> asked;
  uint32_t answer_tag = 0;
  // The device's answers to request(): the tag it was asked under, then the
  // rest (as decrypted, zeroes to the cipher's block). `returned`: the way the
  // flood went, given back with the last one.
  std::vector<std::vector<uint8_t>> responses;
  std::vector<uint8_t> returned;

  explicit FakeNode(uint32_t seed, const char* name) : _name(name) {
    struct Seeded : mesh::RNG {
      uint32_t s;
      void random(uint8_t* d, size_t n) override {
        for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; d[i] = (uint8_t)(s >> 16); }
      }
    } rng;
    rng.s = seed;
    _id = mesh::LocalIdentity(&rng);
  }

  const uint8_t* key() const { return _id.pub_key; }
  // Its key's first bytes in hex, as the test hooks name a contact.
  std::string hex(int bytes = 4) const {
    char b[17] = {};
    for (int i = 0; i < bytes && i < 8; i++) snprintf(b + i * 2, 3, "%02x", _id.pub_key[i]);
    return b;
  }
  void on(const std::string& cmd, const std::string& reply) { replies[cmd] = reply; }

  // A contact (a repeater by default) added as the app adds one. Without a
  // position the frame has none, and the one from its advert stays.
  uint8_t add(uint8_t type = ADV_REPEATER, int32_t lat = 0, int32_t lon = 0) {   // 1e-6 degrees
    _room = type == ADV_ROOM;
    Frame f{ CMD_ADD_UPDATE_CONTACT };
    f.insert(f.end(), _id.pub_key, _id.pub_key + PUB_KEY_SIZE);
    f.push_back(type);
    f.push_back(0);
    f.push_back(0xFF);
    f.insert(f.end(), 64, 0);
    char nm[32] = {};
    snprintf(nm, sizeof(nm), "%s", _name.c_str());
    f.insert(f.end(), nm, nm + 32);
    f.insert(f.end(), 4, 0);
    if (lat || lon) for (const int32_t v : { lat, lon }) for (int k = 0; k < 4; k++) f.push_back((uint8_t)((uint32_t)v >> (8 * k)));
    const Frame r = ask(f);
    knowDevice();
    return r.empty() ? 0xFF : r[0];
  }
  void remove() {
    Frame f{ CMD_REMOVE_CONTACT };
    f.insert(f.end(), _id.pub_key, _id.pub_key + PUB_KEY_SIZE);
    ask(f);
  }

  // A direct message to the device, as a companion sends one (TXT_MSG,
  // plain), timed `ts` by its clock (the device's now by default).
  void dm(const std::string& text, uint32_t ts = 0) {
    knowDevice();
    std::vector<uint8_t> d(5);
    if (!ts) ts = deviceTime();
    memcpy(d.data(), &ts, 4);
    d[4] = TXT_TYPE_PLAIN << 2;
    d.insert(d.end(), text.begin(), text.end());
    send(PAYLOAD_TYPE_TXT_MSG, d.data(), d.size());
  }

  // A post as a room sends it on (TXT_MSG, signed), by the one whose key
  // begins with those 4 bytes.
  void post(const uint8_t* author, const std::string& text, uint32_t ts = 0) {
    std::vector<uint8_t> d(5);
    if (!ts) ts = deviceTime() + ++_sent;
    memcpy(d.data(), &ts, 4);
    d[4] = TXT_TYPE_SIGNED_PLAIN << 2;
    d.insert(d.end(), author, author + 4);
    d.insert(d.end(), text.begin(), text.end());
    payload(PAYLOAD_TYPE_TXT_MSG, d);
  }

  // A request of the device (REQ_TYPE_*, its data); heard straight, or as a
  // flood by those repeaters. Returns its tag.
  uint32_t request(const std::vector<uint8_t>& body, const std::vector<uint8_t>* flood = nullptr) {
    knowDevice();
    const uint32_t tag = deviceTime() + ++_sent;
    std::vector<uint8_t> d(4);
    memcpy(d.data(), &tag, 4);
    d.insert(d.end(), body.begin(), body.end());
    send(PAYLOAD_TYPE_REQ, d.data(), d.size(), flood);
    return tag;
  }
  // An answer nobody asked for, under that tag.
  void respond(uint32_t tag, const std::vector<uint8_t>& body) {
    std::vector<uint8_t> d(4);
    memcpy(d.data(), &tag, 4);
    d.insert(d.end(), body.begin(), body.end());
    payload(PAYLOAD_TYPE_RESPONSE, d);
  }

  // Any bytes, encrypted for the device as this node's.
  void payload(uint8_t type, const std::vector<uint8_t>& d) {
    knowDevice();
    send(type, d.data(), d.size());
  }

  // An advert heard straight (a zero-hop flood): this node's name, type and,
  // unless both are 0, position; or relayed by those (one-byte hashes).
  void advert(uint8_t type, double lat = 0, double lon = 0, const std::vector<uint8_t>& by = {}) {
    uint8_t app[MAX_ADVERT_DATA_SIZE];
    AdvertDataBuilder b = lat || lon ? AdvertDataBuilder(type, _name.c_str(), lat, lon) : AdvertDataBuilder(type, _name.c_str());
    const uint8_t app_len = b.encodeTo(app);
    mesh::Packet p;
    p.header = (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
    p.path_len = (uint8_t)by.size();
    std::copy(by.begin(), by.end(), p.path);
    int len = 0;
    memcpy(&p.payload[len], _id.pub_key, PUB_KEY_SIZE); len += PUB_KEY_SIZE;
    const uint32_t ts = deviceTime() + ++_sent;
    memcpy(&p.payload[len], &ts, 4); len += 4;
    uint8_t* sig = &p.payload[len]; len += SIGNATURE_SIZE;
    memcpy(&p.payload[len], app, app_len); len += app_len;
    p.payload_len = len;
    uint8_t msg[PUB_KEY_SIZE + 4 + MAX_ADVERT_DATA_SIZE];
    memcpy(msg, _id.pub_key, PUB_KEY_SIZE);
    memcpy(msg + PUB_KEY_SIZE, &ts, 4);
    memcpy(msg + PUB_KEY_SIZE + 4, app, app_len);
    _id.sign(sig, msg, PUB_KEY_SIZE + 4 + app_len);
    uint8_t raw[MAX_TRANS_UNIT + 8];
    hear(Frame(raw, raw + p.writeTo(raw)));
  }

  // Runs the device `ms` on, answering every packet of its to this node; the
  // packets to others are left in `others`.
  void serve(uint32_t ms = 3000, std::vector<Frame>* others = nullptr) {
    for (uint32_t t = 0; t < ms; t += 50) {
      pass(50, 50);
      for (const Frame& raw : sent())
        if (!take(raw) && others) others->push_back(raw);
    }
  }

  // One packet off the air: true when it was for this node.
  bool take(const Frame& raw) {
    mesh::Packet p;
    if (!p.readFrom(raw.data(), (uint8_t)raw.size())) return false;
    const uint8_t type = p.getPayloadType();
    if (type == PAYLOAD_TYPE_ANON_REQ) {
      if (p.payload_len < 1 + PUB_KEY_SIZE + CIPHER_MAC_SIZE || p.payload[0] != _id.pub_key[0]) return false;
      memcpy(_dev_pub, &p.payload[1], PUB_KEY_SIZE);
      _id.calcSharedSecret(_secret, _dev_pub);
      uint8_t data[MAX_PACKET_PAYLOAD + 1] = {};
      const int n = mesh::Utils::MACThenDecrypt(_secret, data, &p.payload[1 + PUB_KEY_SIZE], p.payload_len - 1 - PUB_KEY_SIZE);
      const int at = _room ? 8 : 4;   // a room is also told since when to send its posts
      if (n < at) return false;
      const std::string pw((const char*)&data[at], strnlen((const char*)&data[at], n - at));
      logins.push_back(pw);
      if (!answer || pw != password) return true;
      uint8_t r[13];
      const uint32_t now = (uint32_t)time(nullptr);
      memcpy(r, &now, 4);
      r[4] = 0;   // RESP_SERVER_LOGIN_OK
      r[5] = keep_alive;
      r[6] = (permissions & 3) == 3;
      r[7] = permissions;
      const uint32_t blob = ++_sent;   // as a repeater's random blob: no two answers alike
      memcpy(&r[8], &blob, 4);
      r[12] = 1;
      send(PAYLOAD_TYPE_RESPONSE, r, sizeof(r));
      return true;
    }
    if (type == PAYLOAD_TYPE_TXT_MSG) {
      if (p.payload_len < 2 + CIPHER_MAC_SIZE || p.payload[0] != _id.pub_key[0] || p.payload[1] != _dev_pub[0]) return false;
      uint8_t data[MAX_PACKET_PAYLOAD + 1] = {};
      const int n = mesh::Utils::MACThenDecrypt(_secret, data, &p.payload[2], p.payload_len - 2);
      if (n < 5) return false;
      std::string cmd((const char*)&data[5], strnlen((const char*)&data[5], n - 5));
      if ((data[4] >> 2) == TXT_TYPE_PLAIN) {
        texts.push_back(cmd);
        if (acks) ack(data, 5 + cmd.size());
      }
      // "xx|" before the command goes back on the reply (simple_repeater).
      std::string tag;
      if (cmd.size() > 4 && cmd[2] == '|') { tag = cmd.substr(0, 3); cmd = cmd.substr(3); }
      last_tag = tag;
      if (!force_tag.empty()) tag = force_tag;
      commands.push_back(cmd);
      if (!answer || (data[4] >> 2) != TXT_TYPE_CLI_DATA) return true;
      std::string reply;
      if (handler) reply = handler(cmd);
      else {
        auto it = replies.find(cmd);
        reply = it != replies.end() ? it->second : "Unknown command";
      }
      std::vector<uint8_t> r(5);
      const uint32_t now = (uint32_t)time(nullptr) + ++_sent;   // unique, as a repeater's getCurrentTimeUnique()
      memcpy(r.data(), &now, 4);
      r[4] = TXT_TYPE_CLI_DATA << 2;
      reply = tag + reply;
      r.insert(r.end(), reply.begin(), reply.end());
      send(PAYLOAD_TYPE_TXT_MSG, r.data(), r.size());
      return true;
    }
    if (type == PAYLOAD_TYPE_REQ) {
      if (p.payload_len < 2 + CIPHER_MAC_SIZE || p.payload[0] != _id.pub_key[0]) return false;
      knowDevice();
      if (p.payload[1] != _dev_pub[0]) return false;
      uint8_t data[MAX_PACKET_PAYLOAD + 1] = {};
      const int n = mesh::Utils::MACThenDecrypt(_secret, data, &p.payload[2], p.payload_len - 2);
      if (n >= 5 && asked) {
        uint32_t tag;
        memcpy(&tag, data, 4);
        const std::vector<uint8_t> d = asked(std::vector<uint8_t>(data + 4, data + n));
        if (answer) respond(answer_tag ? answer_tag : tag, d);
        return true;
      }
      if (n < 5 || data[4] != REQ_TELEMETRY || !p.isRouteFlood()) return false;
      discoveries++;
      if (!answer) return true;
      // As a repeater answers a flooded request (simple_repeater's
      // onPeerDataRecv): a path return of the flood's path, the response
      // riding on it -- the request's tag, then telemetry (LPP: voltage).
      std::vector<uint8_t> d;
      d.push_back(pathLen(route));
      d.insert(d.end(), route.begin(), route.end());
      d.push_back(PAYLOAD_TYPE_RESPONSE);
      d.insert(d.end(), data, data + 4);
      const uint8_t lpp[] = { 1, 0x74, 0x01, (uint8_t)(++_sent) };   // no two answers alike
      d.insert(d.end(), lpp, lpp + sizeof(lpp));
      send(PAYLOAD_TYPE_PATH, d.data(), d.size(), &back);
      return true;
    }
    if (type == PAYLOAD_TYPE_RESPONSE || type == PAYLOAD_TYPE_PATH) {
      if (p.payload_len < 2 + CIPHER_MAC_SIZE || p.payload[0] != _id.pub_key[0] || p.payload[1] != _dev_pub[0]) return false;
      uint8_t data[MAX_PACKET_PAYLOAD + 1] = {};
      const int n = mesh::Utils::MACThenDecrypt(_secret, data, &p.payload[2], p.payload_len - 2);
      int at = 0;
      if (type == PAYLOAD_TYPE_PATH) {   // the response rides on the path returned
        const int path = (data[0] & 63) * ((data[0] >> 6) + 1);
        at = 1 + path + 1;
        if (n < at + 4 || data[1 + path] != PAYLOAD_TYPE_RESPONSE) return false;
        returned.assign(data + 1, data + 1 + path);
      }
      if (n < at + 4) return false;
      responses.emplace_back(data + at, data + n);
      return true;
    }
    return false;
  }

private:
  static const uint8_t REQ_TELEMETRY = 0x03;   // REQ_TYPE_GET_TELEMETRY_DATA
  uint8_t pathLen(const std::vector<uint8_t>& hashes) const {
    return (uint8_t)(((hash_size - 1) << 6) | (hashes.size() / hash_size));
  }

  // "Got it" for a message: the hash the device keeps for it.
  void ack(const uint8_t* data, size_t len) {
    mesh::Packet p;
    p.header = (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT;
    p.path_len = 0;
    mesh::Utils::sha256(p.payload, 4, data, (int)len, _dev_pub, PUB_KEY_SIZE);
    p.payload_len = 4;
    uint8_t raw[MAX_TRANS_UNIT + 8];
    hear(Frame(raw, raw + p.writeTo(raw)));
  }

  // The device's key, for a message it didn't start (a login does it too).
  void knowDevice() {
    const Frame k = devicePub();
    if (k.size() != PUB_KEY_SIZE || !memcmp(_dev_pub, k.data(), PUB_KEY_SIZE)) return;
    memcpy(_dev_pub, k.data(), PUB_KEY_SIZE);
    _id.calcSharedSecret(_secret, _dev_pub);
  }

  // A packet to the device, heard straight (direct, no hops), or with `flood`
  // a flood relayed by those repeaters.
  void send(uint8_t type, const uint8_t* data, size_t len, const std::vector<uint8_t>* flood = nullptr) {
    mesh::Packet p;
    p.header = (type << PH_TYPE_SHIFT) | (flood ? ROUTE_TYPE_FLOOD : ROUTE_TYPE_DIRECT);
    p.path_len = 0;
    if (flood) {
      p.path_len = pathLen(*flood);
      std::copy(flood->begin(), flood->end(), p.path);
    }
    p.payload[0] = _dev_pub[0];
    p.payload[1] = _id.pub_key[0];
    p.payload_len = 2 + mesh::Utils::encryptThenMAC(_secret, &p.payload[2], data, (int)len);
    uint8_t raw[MAX_TRANS_UNIT + 8];
    const int n = p.writeTo(raw);
    hear(Frame(raw, raw + n));
  }

  mesh::LocalIdentity _id;
  std::string _name;
  uint8_t _dev_pub[PUB_KEY_SIZE] = {};
  uint8_t _secret[PUB_KEY_SIZE] = {};
  uint32_t _sent = 0;
  bool _room = false;
};

// A channel's other end: puts the channel on the device (setUp) and talks on
// it as another companion would.
class FakeChannel {
public:
  std::vector<std::string> heard;   // the device's messages on it, "Name: text"

  FakeChannel(uint8_t slot, const char* name, uint8_t secret) : _slot(slot), _name(name) {
    memset(_ch.secret, 0, sizeof(_ch.secret));
    memset(_ch.secret, secret, 16);
    mesh::Utils::sha256(_ch.hash, sizeof(_ch.hash), _ch.secret, 16);
  }
  void setUp() { set(_name, _ch.secret); }
  void remove() { const uint8_t none[16] = {}; set("", none); }

  void say(const std::string& who, const std::string& text, const std::vector<uint8_t>& path = {}) {
    std::vector<uint8_t> d(5);
    const uint32_t ts = deviceTime() + ++_sent;
    memcpy(d.data(), &ts, 4);
    d[4] = 0;
    const std::string all = who + ": " + text;
    d.insert(d.end(), all.begin(), all.end());
    payload(PAYLOAD_TYPE_GRP_TXT, d, path);
  }
  // Any bytes, encrypted for the channel.
  void payload(uint8_t type, const std::vector<uint8_t>& d, const std::vector<uint8_t>& path = {}) {
    mesh::Packet p;
    p.header = (type << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
    p.path_len = (uint8_t)path.size();
    std::copy(path.begin(), path.end(), p.path);
    p.payload[0] = _ch.hash[0];
    p.payload_len = 1 + mesh::Utils::encryptThenMAC(_ch.secret, &p.payload[1], d.data(), (int)d.size());
    uint8_t raw[MAX_TRANS_UNIT + 8];
    hear(Frame(raw, raw + p.writeTo(raw)));
  }
  // Runs the device `ms` on; what it said here is in `heard`.
  void listen(uint32_t ms = 3000) {
    for (uint32_t t = 0; t < ms; t += 50) {
      pass(50, 50);
      for (const Frame& raw : sent()) {
        mesh::Packet p;
        if (!p.readFrom(raw.data(), (uint8_t)raw.size()) || p.getPayloadType() != PAYLOAD_TYPE_GRP_TXT || p.payload[0] != _ch.hash[0]) continue;
        uint8_t d[MAX_PACKET_PAYLOAD + 1] = {};
        const int n = mesh::Utils::MACThenDecrypt(_ch.secret, d, &p.payload[1], p.payload_len - 1);
        if (n > 5) heard.push_back(std::string((const char*)&d[5], strnlen((const char*)&d[5], n - 5)));
      }
    }
  }

private:
  void set(const char* name, const uint8_t* secret) {
    Frame f{ 32, _slot };   // CMD_SET_CHANNEL
    f.insert(f.end(), name, name + strlen(name));
    f.resize(2 + 32, 0);
    f.insert(f.end(), secret, secret + 16);
    ASSERT_EQ(ask(f), Frame{ RESP_OK });
  }
  uint8_t _slot;
  const char* _name;
  mesh::GroupChannel _ch;
  uint32_t _sent = 0;
};

}  // namespace fw
