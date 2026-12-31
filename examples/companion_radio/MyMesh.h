#pragma once

#include "TextFit.h"
#include <Arduino.h>
#include <Mesh.h>
#include <helpers/ui/DisplayDriver.h>
#include "Features.h"   // FEAT_RX_POWERSAVE, used by MyMesh.cpp

// Forward declaration for UITask
class UITask;

/*------------ Frame Protocol --------------*/
#define FIRMWARE_VER_CODE 14   // 14: CMD_RUN_CLI_COMMAND, as upstream

// Fallback only -- every real build (local or CI) goes through build.sh, which
// always injects its own FIRMWARE_BUILD_DATE (today's date at build time).
// __DATE__ is the compiler's own "Mmm dd yyyy" build-date macro, so a
// `pio run` invoked directly (bypassing build.sh -- e.g. an IDE's Build
// button) still shows the date it was actually compiled, instead of a
// hardcoded string that would otherwise go stale and never change again.
#ifndef FIRMWARE_BUILD_DATE
#define FIRMWARE_BUILD_DATE __DATE__
#endif

// Fallback only -- every real build (local or CI) goes through build.sh, which
// always injects FIRMWARE_VERSION itself (the pushed tag name for a release,
// "dev-<commit>" otherwise; see build-solo-firmwares.yml). This default only
// shows up for a `pio run` invoked directly, bypassing build.sh entirely --
// a plain "dev build" stamped with its compile date instead of a specific
// version number that would otherwise be hardcoded here and go stale (and
// misleadingly claim to BE that version) the moment development moves on.
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "dev-" __DATE__
#endif

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
#include <InternalFileSystem.h>
#elif defined(RP2040_PLATFORM)
#include <LittleFS.h>
#elif defined(ESP32)
#include <helpers/esp32/InternalFS.h>
#endif

#include "DataStore.h"
#include "NodePrefs.h"
#if FEAT_KID_MODE
#include "ui-core/KidMode.h"
#endif
#include "ScopeList.h"
#include "BotLog.h"
#if FEAT_SD_BACKUP
#include "ui-core/BackupFile.h"
#endif
#include <helpers/MeshEventListener.h>

#include <RTClib.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/BaseSerialInterface.h>
#include <helpers/IdentityStore.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <target.h>

/* ---------------------------------- CONFIGURATION ------------------------------------- */

// LORA_FREQ/BW/SF/CR fallbacks now live in NodePrefs.h (DataStore.cpp needs them too).
#ifndef LORA_TX_POWER
#define LORA_TX_POWER 20
#endif
#ifndef MAX_LORA_TX_POWER
#define MAX_LORA_TX_POWER LORA_TX_POWER
#endif
#ifndef MIN_LORA_TX_POWER
#define MIN_LORA_TX_POWER -9   // the SX1262's; more with an amplifier after it
#endif

#ifndef MAX_CONTACTS
#define MAX_CONTACTS 100
#endif

#ifndef OFFLINE_QUEUE_SIZE
#define OFFLINE_QUEUE_SIZE 16
#endif

#ifndef BLE_NAME_PREFIX
#define BLE_NAME_PREFIX "MeshCore-"
#endif

#include <helpers/BaseChatMesh.h>
#include <helpers/TransportKeyStore.h>
#include <helpers/MeshEventListener.h>

/* -------------------------------------------------------------------------------------- */

#define REQ_TYPE_GET_STATUS             0x01 // same as _GET_STATS
#define REQ_TYPE_KEEP_ALIVE             0x02
#define REQ_TYPE_GET_TELEMETRY_DATA     0x03

// The adverts heard lately, contacts or not (onDiscoveredContact()): the
// path each came by, and for a node not added (auto-add off for its type,
// past the hop limit, the table full) enough to add it later from Nodes --
// the whole key, its type and position. RAM only: gone at a restart.
struct AdvertPath {
  uint8_t pub_key[PUB_KEY_SIZE];
  uint8_t path_len;   // as the packet had it: hops() of them
  uint8_t type;       // ADV_TYPE_*
  char    name[32];
  uint32_t recv_timestamp;
  int32_t lat_e6, lon_e6;   // 0,0: none in the advert
  uint8_t path[MAX_PATH_SIZE];
  uint8_t hops() const { return path_len & 63; }
};

struct DiscoverResult {
  char    name[32];   // contact name if known, "" if unknown (use type label)
  uint8_t type;       // ADV_TYPE_REPEATER / ADV_TYPE_SENSOR / ADV_TYPE_ROOM
  bool    is_known;   // true = in contacts[], false = new unknown node
  int8_t  rssi;       // RSSI of the response as received by us (dBm)
  int8_t  snr_x4;     // SNR of the response as received by us (dB × 4)
  int8_t  remote_snr_x4; // SNR at which responder heard our request (dB × 4)
  uint8_t pub_key[PUB_KEY_SIZE];
  uint32_t timestamp;
};

#define EXPECTED_ACK_TABLE_SIZE 8

class TrailStore;

class MyMesh : public BaseChatMesh, public DataStoreHost {
public:
  // Everything MyMesh tells the on-device UI goes through this one interface
  // (set with setListener()); MyMesh itself has no UI concepts. Upstream's
  // events are its MeshEventListener; what is added here is this fork's --
  // events and device controls upstream doesn't have (yet). Every method
  // here defaults to a no-op, so an upstream-style listener still works.
  class Listener : public MeshEventListener {
    public:
      // ---- Solo fork extensions ----
      // onMessageRecv() plus the signed-message author prefix (a room post's
      // real author; extra_len 0 otherwise). MyMesh calls this one; the
      // default forwards to the upstream method.
      virtual void onMessageRecvEx(mesh::Packet *pkt, const ContactInfo &from, uint8_t txt_type, uint32_t sender_timestamp,
                                   const uint8_t* extra, int extra_len, const char* text) {
        onMessageRecv(pkt, from, txt_type, sender_timestamp, text);
      }
      // onChannelMessageRecv() plus the channel slot and sender timestamp.
      virtual void onChannelMessageRecvEx(mesh::Packet *pkt, uint8_t channel_idx, ChannelDetails& channel_details,
                                          uint32_t timestamp, const char* text) {
        onChannelMessageRecv(pkt, channel_details, text);
      }
      // Any advert heard (contact or discover response) -- sound/notify hook.
      virtual void onAdvertHeard(bool was_flood) { }
      // Our own channel send (app, bot) to mirror into on-device history.
      // Returns the history ring position, or -1 if none is kept.
      virtual int addChannelMsg(uint8_t channel_idx, const char* text, uint32_t timestamp = 0,
                                const uint8_t* path = nullptr, uint8_t path_len = 0,
                                bool own_message = false) { return -1; }
      // Mirror of our own channel post, framed "Me: " (see MessagesScreen).
      // text_len < 0: text is null-terminated; otherwise only text_len bytes.
      int addOwnChannelMsg(uint8_t channel_idx, const char* text, int text_len = -1, uint32_t timestamp = 0) {
        char buf[MAX_TEXT_LEN + 8];   // "Me: "(4) + text(MAX_TEXT_LEN) + margin
        if (text_len < 0) textfit::fmt(buf, sizeof(buf), "Me: %s", text);
        else              snprintf(buf, sizeof(buf), "Me: %.*s", text_len, text);
        return addChannelMsg(channel_idx, buf, timestamp, nullptr, 0, true);
      }
      // Arm the "relayed into mesh" tracker on ring position pos (seq:
      // lastChannelRelaySeq()), and report each repeater echo heard for it.
      virtual void armChannelRelay(int pos, uint32_t seq) { }
      virtual void onChannelRelayed(uint32_t seq, const uint8_t* repeater_hash = nullptr, uint8_t hash_size = 0) { }
      // DM history entry: incoming (path = route taken) or our own outgoing
      // send from the app/bot (ack_tag/ack_deadline_ms drive the marker).
      virtual void addDMMsg(const uint8_t* pub_key, bool outgoing, const char* text, uint32_t sender_timestamp = 0,
                            uint32_t ack_tag = 0, uint32_t ack_deadline_ms = 0, uint8_t resends = 0,
                            const uint8_t* path = nullptr, uint8_t path_len = 0) { }
      // An incoming chat DM or room post into history (addDMMsg): a room post
      // with its author in front, "Name: text" (by the signed message's pubkey
      // prefix in `extra`, a short hex when unknown). Other types: nothing.
      void fileIncomingDM(const mesh::Packet* pkt, const ContactInfo& from, uint32_t sender_timestamp,
                          const uint8_t* extra, int extra_len, const char* text);
      // Results of on-device-UI-initiated requests (sendRoomLogin/sendAdminCommand).
      virtual void onRoomLoginResult(const uint8_t* pub_key, bool success, uint8_t permissions) { }
      virtual void onAdminReply(const uint8_t* pub_key, const char* text) { }
      // A [LOC] share (pub_key set = verified DM; null = channel/room, by name).
      virtual void onSharedLocation(const uint8_t* pub_key, const char* name,
                                    int32_t lat_1e6, int32_t lon_1e6, uint32_t ts, bool verified) { }
      // An SOS with a position: unlike a share, always kept (name as above).
      // ring: SOS > Receive wants a sound for it (noteSos()).
      virtual void onSosPosition(const uint8_t* pub_key, const char* name,
                                 int32_t lat_1e6, int32_t lon_1e6, bool verified, bool ring) {}
      virtual void onSosNoPosition(const char* name, bool ring) {}
      // Someone's SOS called off by them (MECP B03): its pin goes (name as above).
      virtual void onSosEnded(const uint8_t* pub_key, const char* name, bool verified) {}
      // A fresh advert that carries a position (an SOS beacon among them).
      virtual void onAdvertPosition(const uint8_t* pub_key, const char* name, int32_t lat_1e6, int32_t lon_1e6) {}
      // A contact / channel slot is gone -- drop references to it.
      virtual void onContactRemoved(const uint8_t* pub_key) { }
      virtual void onLanguagePack() { }   // a pack came or went (MyMeshLang.h); ui_lang set
      virtual void onChannelRemoved(uint8_t channel_idx) { }
#if FEAT_KID_MODE
      virtual void onChannelReplaced(uint8_t channel_idx, bool secret_changed, bool kid_invalidated) {
        (void)channel_idx; (void)secret_changed; (void)kid_invalidated;
      }
#endif
      // The trail being recorded, or loaded (MyMeshTrail.h reads it out).
      virtual const TrailStore* liveTrail() { return nullptr; }
      // A save the flash didn't take (full): kept in RAM only, tried again.
      virtual void onSaveFailed() { }
      // Remote bot device actions (!gps/!buzz/!gpioN), gated by bot_actions_* prefs.
      virtual void botSetGPS(bool on) { }
      virtual void botHoldGPS(bool on) { }   // on while a !gps fix waits, the user's switch untouched
      virtual bool botGpsHeld() { return false; }   // an SOS has the GPS: !gps is refused
      virtual void botBuzz(int seconds) { }
      virtual bool botSetGPIO(int idx, bool on) { return false; }
      virtual bool botGetGPIO(int idx, bool& is_output, bool& value) { return false; }
      virtual bool botGetGPIOAnalog(int idx, int& millivolts) { return false; }
      // Controlled reboot/power-off (CLI/app "reboot"): the listener flushes
      // its state and restarts. Returns false if it doesn't handle it, and
      // MyMesh then flushes and reboots by itself.
      virtual bool requestShutdown(bool restart) { return false; }
      // Every packet heard / sent, for a picture of the mesh at work
      // (ui-core/PacketFlow.h). Called before the packet is handled.
      virtual void onPacketHeard(const mesh::Packet* pkt) { }
      virtual void onPacketSent(const mesh::Packet* pkt) { }
      // A companion CLI command MyMesh has no answer for (its settings keys):
      // the reply into `reply` (n bytes), false when unknown.
      virtual bool onCliCommand(const char* command, char* reply, int n) { return false; }
  };

  MyMesh(mesh::Radio &radio, mesh::RNG &rng, mesh::RTCClock &rtc, SimpleMeshTables &tables, DataStore& store);

  void begin();
  void setListener(Listener* listener) { _listener = listener; }
  void startInterface(BaseSerialInterface &serial);

  const char *getNodeName();
  NodePrefs *getNodePrefs();
  uint32_t getBLEPin();
  void setBLEPin(uint32_t active_pin);

  void loop();
  void handleCmdFrame(size_t len);
  bool advert();        // zero-hop: only nodes in direct range hear it
  // Self-advert honouring advert_loc_policy, with the coordinates snapped to
  // advert_loc_prec's grid. Every advert this node builds goes through it
  // (manual, flood, auto, phone-app and contact export).
  mesh::Packet* createOwnAdvert();
  bool advertFlood();   // flooded (default scope), as the app's "Advert" with flood
  // An SOS beacon: zero-hop or flood (default scope), with this position (when
  // there is one) at full precision whatever advert_loc_policy says: starting
  // an SOS is the consent to give it.
  bool advertSos(bool with_pos, int32_t lat_1e6, int32_t lon_1e6, bool flood = false);
  // While an SOS runs: no auto-advert, whose position follows Privacy (coarse,
  // or none) and would move the SOS on the map of whoever follows it.
  void holdAutoAdvert(bool hold) { _auto_advert_held = hold; }
  void sendNodeDiscoverReq();
  void enterCLIRescue() override;

  int  getRecentlyHeard(AdvertPath dest[], int max_num);
  // The table itself, newest first (sorted in place): no copy of it.
  const AdvertPath* recentlyHeard(int& count);
  // The hops of a node's last advert heard (since the start), or -1.
  int  advertHops(const uint8_t* pub_key) const;
  int  getDiscoverResults(DiscoverResult dest[], int max_count);

  // On-device contact management — lets Nearby Nodes add a discovered node or
  // delete a contact without the phone app. Mirrors the CMD_ADD/REMOVE paths.
  bool addDiscoveredContact(const uint8_t* pub_key, const char* name, uint8_t type,
                            int32_t lat_e6 = 0, int32_t lon_e6 = 0);
  bool deleteContactByKey(const uint8_t* pub_key);

  // Settings > Contacts > "Expire" / "Prune now" -- a contact with no
  // advert/update (ContactInfo::lastmod) within NodePrefs::contactExpiryDays(
  // _prefs.contact_expiry_idx) days is eligible for removal; index 0 = Off.
  // Favourites are always exempt. Both take the threshold from that one
  // NodePrefs table, the same one the Settings row labels itself from.
  uint32_t staleContactThresholdSecs() const;   // 0 when expiry is Off
  // How many contacts pruneStaleContacts() would remove right now, without
  // removing anything -- backs the confirm dialog. 0 whenever expiry is Off.
  // Not const: BaseChatMesh::getContactByIdx() isn't either.
  int countStaleContacts();
  // Removes every non-favourite contact whose lastmod is older than the
  // configured threshold. Returns the number actually removed. The contacts
  // are saved before it returns, under "Please wait" (LongTask.h): most of
  // their files change.
  int pruneStaleContacts();

  // Ping/Trace functionality
  #define PING_RESULT_MAX 4
  typedef void (*PingCallback)(uint32_t tag, int16_t snr_out_x4, int16_t snr_back_x4, uint32_t rtt_ms);
  
  #define TRACE_SNR_MAX 16   // per-hop SNRs kept of a trace (a round trip over up to 8 repeaters)
  struct PingResult {
    uint32_t tag;
    uint32_t auth_code;
    int16_t snr_out_x4;    // SNR out (to first hop) × 4
    int16_t snr_back_x4;   // SNR back (from last hop to us) × 4
    uint32_t rtt_ms;       // Round-trip time in milliseconds
    bool received;
    unsigned long sent_ms;
    uint8_t n_snr;                    // hops of the trace that were heard back
    int8_t  snrs_x4[TRACE_SNR_MAX];   // SNR × 4 at each hop, in path order
  };

  uint32_t sendPing(const uint8_t* dest_pubkey, uint8_t hash_width = 1, uint32_t* est_timeout = nullptr);
  // A trace over an explicit route: `path` is `hops` hashes of `hash_width`
  // (1, 2 or 4) bytes each, in the order the packet visits them. The reply
  // only reaches us if the last hop's retransmission is heard, so a route to
  // a far node goes out and back (A B dest B A). Returns the tag, 0 on failure.
  uint32_t sendTrace(const uint8_t* path, uint8_t hops, uint8_t hash_width, uint32_t* est_timeout = nullptr);
  // Writes a route into a stored contact (hash_size 1..3 bytes, `hops` of them; 0: direct).
  // `pin` keeps it (CONTACT_FLAG_ROUTE_PINNED): not replaced by a heard path or a failed send.
  bool setContactPinned(const uint8_t* pub_key, bool pin);   // keep / release the stored route
  bool setContactPath(const uint8_t* pub_key, const uint8_t* path, uint8_t hash_size, uint8_t hops, bool pin = false);
  void setPingCallback(PingCallback cb);
  // Path discovery from this device's UI (PathEditor::discover()): the node is
  // asked by flood, and its reply brings the way the flood reached it (out)
  // and the way the reply came back (in), as encoded path lengths and hashes,
  // to the callback. The tag, 0 when not sent. One at a time; the app's own
  // discovery (CMD_SEND_PATH_DISCOVERY_REQ) is answered to the app as before.
  typedef void (*DiscoverCallback)(const uint8_t* pub_key, const uint8_t* out_path, uint8_t out_path_len,
                                   const uint8_t* in_path, uint8_t in_path_len);
  uint32_t sendPathDiscovery(const uint8_t* pub_key, DiscoverCallback cb, uint32_t* est_timeout = nullptr);
  void cancelPathDiscovery() { _ui_discovery = 0; }
  // A request from this device's UI (NodeStatus): REQ_TYPE_GET_STATUS or
  // _GET_TELEMETRY_DATA, whose answer goes to the callback without its tag,
  // however late, until the next one is sent. The app's own requests are
  // answered to the app as before. False when not sent.
  typedef void (*AnswerCallback)(const uint8_t* data, uint8_t len);
  bool sendUiRequest(const uint8_t* pub_key, uint8_t req_type, AnswerCallback cb, uint32_t* est_timeout);
  // One with a body of its own (Neighbours), its type first.
  bool sendUiRequest(const uint8_t* pub_key, const uint8_t* body, uint8_t len, AnswerCallback cb, uint32_t* est_timeout);
  void clearPingResult(uint32_t tag);
  PingResult* getPingResult(uint32_t tag);

protected:
  float getAirtimeBudgetFactor() const override;
  int getInterferenceThreshold() const override;
  bool getCADEnabled() const override;
  int getAGCResetInterval() const override {
    return ((int)_prefs.agc_reset_interval) * 4000;   // milliseconds
  }
  int calcRxDelay(float score, uint32_t air_time) const override;
  uint32_t getRetransmitDelay(const mesh::Packet *packet) override;
  uint32_t getDirectRetransmitDelay(const mesh::Packet *packet) override;
  uint8_t getExtraAckTransmitCount() const override;
  bool filterRecvFloodPacket(mesh::Packet* packet) override;
  bool allowPacketForward(const mesh::Packet* packet) override;
  bool isRepeatLooped(const mesh::Packet* packet) const;
  // Overhear suppression only makes sense while repeating; gated behind its own
  // opt-in pref (Tools > Repeater > Suppress dup).
  bool wantsOverhearSuppress() const override { return repeating() && _prefs.repeat_suppress_dup; }

  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis);
  void sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis=0) override;
  void sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis=0) override;

  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;
  void logRx(mesh::Packet* pkt, int len, float score) override { if (_listener) _listener->onPacketHeard(pkt); }
  void logTx(mesh::Packet* pkt, int len) override { if (_listener) _listener->onPacketSent(pkt); }
  bool isAutoAddEnabled() const override;
  bool shouldAutoAddContactType(uint8_t type) const override;
  bool shouldOverwriteWhenFull() const override;
  uint8_t getAutoAddMaxHops() const override;
  void onContactsFull() override;
  void onContactOverwrite(const uint8_t* pub_key) override;
  bool onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path, uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  void onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) override;
  void onAdvertRecv(mesh::Packet* packet, const mesh::Identity& id, uint32_t timestamp, const uint8_t* app_data, size_t app_data_len) override;
  void onDiscoveredAdvert(bool was_flood) override;
  void onContactPathUpdated(const ContactInfo &contact) override;
  ContactInfo* processAck(const uint8_t *data) override;
  void queueMessage(const ContactInfo &from, uint8_t txt_type, mesh::Packet *pkt, uint32_t sender_timestamp,
                    const uint8_t *extra, int extra_len, const char *text);

  void onMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                     const char *text) override;
  void onCommandDataRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                         const char *text) override;
  void onCLICommandRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                         const char *text, char* reply) override;
  void onSignedMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                           const uint8_t *sender_prefix, const char *text) override;
  void onChannelMessageRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint32_t timestamp,
                            const char *text) override;
  void onChannelDataRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint16_t data_type,
                         const uint8_t *data, size_t data_len) override;

  uint8_t onContactRequest(const ContactInfo &contact, uint32_t sender_timestamp, const uint8_t *data,
                           uint8_t len, uint8_t *reply) override;
  void onContactResponse(const ContactInfo &contact, const uint8_t *data, uint8_t len) override;
  void onControlDataRecv(mesh::Packet *packet) override;
  void onRawDataRecv(mesh::Packet *packet) override;
  void onTraceRecv(mesh::Packet *packet, uint32_t tag, uint32_t auth_code, uint8_t flags,
                   const uint8_t *path_snrs, const uint8_t *path_hashes, uint8_t path_len) override;

  uint32_t calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const override;
  uint32_t calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const override;
  void onSendTimeout() override;
  void onAckRecv(mesh::Packet* packet, uint32_t ack_crc) override;          // APC: ACK SNR sample
  // APC internals (see MyMesh.cpp): one reverse-link SNR sample, a lost-confirmation
  // ramp-up, and tracking an originated flood so its echo (or absence) can be scored.
  // The heard-echo sampling itself lives in filterRecvFloodPacket() (declared below).
  void apcSampleSnr(float snr);
  void apcOnFailure();
  void apcTrackFloodSend(const mesh::Packet* pkt);
  void trackRelaySend(const mesh::Packet* pkt);   // arm the UI relayed-into-mesh tracker
public:
  // Seq of the most recently tracked channel send — the UI records it on the
  // outgoing history entry so a heard echo (onChannelRelayed) can match it back.
  uint32_t lastChannelRelaySeq() const { return _last_relay_seq; }

  // Mirror a channel post this device just originated (sendGroupMessage
  // already succeeded) into the on-device history AND arm its "Relayed by"
  // tracker in one call -- every caller (CMD_SEND_CHANNEL_TXT_MSG, the three
  // Remote Bot reply/command/locfix paths) needs both, always in this order,
  // and a caller that adds the history entry without arming the tracker
  // right after (an easy line to forget) silently never shows repeater
  // confirmations for that message. sendGroupMessage's sendFloodScoped(
  // GroupChannel&, ...) already calls trackRelaySend() unconditionally, so
  // lastChannelRelaySeq() is already the seq for the send just made.
  int mirrorOwnChannelMsg(uint8_t channel_idx, const char* text, int text_len = -1, uint32_t timestamp = 0) {
    if (!_listener
#if FEAT_KID_MODE
        || !kidChannelAllowed(channel_idx)
#endif
    ) return -1;
    int pos = _listener->addOwnChannelMsg(channel_idx, text, text_len, timestamp);
    if (pos >= 0) _listener->armChannelRelay(pos, lastChannelRelaySeq());
    return pos;
  }
private:

  // DataStoreHost methods
  // A contact met twice while loading (a save of the contact files cut off
  // after a removal moved it a file down, DataStore::saveContacts()): the newer
  // copy stays, in the first one's place.
  bool onContactLoaded(const ContactInfo& contact) override {
    if (ContactInfo* had = lookupContactByPubKey(contact.id.pub_key, PUB_KEY_SIZE)) {
      if (contact.lastmod > had->lastmod) { *had = contact; had->shared_secret_valid = false; }
      return true;
    }
    return addContact(contact);
  }
  bool getContactForSave(uint32_t idx, ContactInfo& contact) override { return getContactByIdx(idx, contact); }
  bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) override { return setChannel(channel_idx, ch); }
  bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) override { return getChannel(channel_idx, ch); }

  void clearPendingReqs() {
    pending_login = pending_status = pending_telemetry = pending_discovery = pending_req = ui_pending_login = 0;
  }

public:
  // On-device UI login to a room/repeater contact — no phone app required.
  // The room server's ACL grants permission per-identity (self_id), not per
  // command source, so this reuses the same sendLogin() the BLE CMD_SEND_LOGIN
  // path uses; the async result lands in onContactResponse() and is pushed to
  // the UI via Listener::onRoomLoginResult().
  bool sendRoomLogin(const ContactInfo& contact, const char* password, uint32_t& est_timeout) {
    if (sendLogin(contact, password, est_timeout) == MSG_SEND_FAILED) return false;
    clearPendingReqs();
    memcpy(&ui_pending_login, contact.id.pub_key, 4); // match this in onContactResponse()
    return true;
  }

  // Called by a screen that gave up waiting on its own sendRoomLogin() (Cancel
  // or a timeout) so a reply that arrives after doesn't get misrouted:
  // UITask::onRoomLoginResult() dispatches by whichever screen is *currently*
  // showing, not by who actually sent the request, so a late reply landing
  // after the requester navigated away is delivered to whatever screen the
  // user is on instead -- which then persists its own unrelated login state
  // (e.g. a different screen's _login_pw) as if it were that reply's answer.
  // Pubkey-guarded so this is a no-op if a newer request (this screen retrying,
  // or a different screen entirely) has since overwritten ui_pending_login.
  void cancelUiPendingLogin(const uint8_t* pub_key) {
    if (ui_pending_login && memcmp(&ui_pending_login, pub_key, 4) == 0) ui_pending_login = 0;
  }

  // On-device UI logout: drops the local keep-alive tracking (mirrors the app's
  // CMD_LOGOUT) and forgets the saved password, so the next room open prompts
  // for credentials again instead of silently re-using them. No packet is sent
  // to the server -- the room ACL has no session state to tear down, this is
  // purely local "forget this login" bookkeeping.
  void logoutRoom(const uint8_t* pub_key) {
    stopConnection(pub_key);
    forgetRoomPassword(pub_key);
  }

  // On-device-saved room/repeater login passwords, persisted to flash (own
  // small file, independent of /contacts3) so a room that's already been
  // logged into doesn't need its password retyped after reboot.
  bool saveRoomPassword(const uint8_t* pub_key, const char* password);
  bool getRoomPassword(const uint8_t* pub_key, char* out_password, uint8_t max_len);
  void forgetRoomPassword(const uint8_t* pub_key);   // nullptr: those whose contact is gone
  // The i-th saved one (from 0): its 4-byte key prefix and password; how many there are.
  int  roomPasswordAt(int i, uint8_t* key4, char* out_password, uint8_t max_len);

  // On-device channel add/edit/delete (Messages > Channels). Shares the exact
  // setChannel + saveChannels + onChannelRemoved-cleanup sequence the
  // CMD_SET_CHANNEL BLE handler already performs, so both paths stay in sync.
  bool setChannelLocal(uint8_t idx, const ChannelDetails& ch);

  // On-device favourite toggle (Messages > Contacts/Rooms > Fav). Writes the
  // same ContactInfo::flags bit 0 the app's starred-contact flag uses, so the
  // "fav" list filters work without the app.
  bool setContactFavourite(const uint8_t* pub_key, bool fav);

  // On-device per-contact telemetry permissions (Nodes): ContactInfo::flags
  // bits 1-3 = status / location / sensors, read where Settings > Privacy says
  // "Allowed" (onContactRequest). The same bits the app's per-contact toggles write.
  bool setContactTelemetry(const uint8_t* pub_key, uint8_t perms);

  // On-device path reset (Nodes): forget the learned route; the next message
  // floods and learns a new one, as CMD_RESET_PATH does.
  bool resetContactPath(const uint8_t* pub_key);

  // Factory reset (CMD_FACTORY_RESET, Settings on the device): the serial link
  // off, then every file and setting erased, keys too. The caller reboots.
  bool factoryReset();

  // Companion CLI (MyMeshCli.h): CMD_RUN_CLI_COMMAND's text in, the reply out.
  bool handleCliCommand(const char* command, char* reply, int n);
  // "optsall" (MyMeshCli.h): every setting's opts, a frame each, as the link takes them.
  void cliStreamOpts(const char* tag);   // tag: "xx|" before each frame, or null
  // A command from a contact over the mesh (remote CLI) is being run: what
  // only the owner may do (read and send messages) is refused for it.
  bool cliIsRemote() const { return _remote_cli; }

  // On-device "remote admin" (Tools > Admin): send a CLI command to a node
  // you're logged into with admin permission (see ClientACL::isAdmin()). The
  // reply is a text frame (TXT_TYPE_CLI_DATA) delivered via onCommandDataRecv();
  // this just tracks which contact's reply AdminScreen is currently waiting on.
  // Sent as "~x|<command>": the node puts the prefix on its reply, so a late
  // one to an earlier command, or one to the app's terminal, isn't taken for
  // this one's (onCommandDataRecv).
  static const int ADMIN_TAG_LEN = 3;
  bool sendAdminCommand(const ContactInfo& contact, const char* cmd_text, uint32_t& est_timeout) {
    char tagged[MAX_TEXT_LEN + 1];
    const size_t len = strlen(cmd_text);
    if (len + ADMIN_TAG_LEN > MAX_TEXT_LEN) return false;
    const bool tag = len >= 2;   // shorter, a node takes no prefix
    _admin_tag = _admin_tag >= 'z' || _admin_tag < 'a' ? 'a' : _admin_tag + 1;
    if (tag) textfit::fmt(tagged, sizeof(tagged), "~%c|%s", _admin_tag, cmd_text);
    if (sendCommandData(contact, rtc_clock.getCurrentTime(), 0, TXT_TYPE_CLI_DATA, tag ? tagged : cmd_text, est_timeout) == MSG_SEND_FAILED)
      return false;
    _admin_tagged = tag;
    memcpy(&ui_pending_admin_reply, contact.id.pub_key, 4);
    return true;
  }

  // A CLI command's save waits while a batch is open (MyMeshCli.h "batch on"):
  // a configurator's backup sets dozens of keys, and each /prefs.json write
  // takes about a second on the nRF52. Other callers (the UI, shutdown) still
  // write at once, taking the batch's changes with them.
  void savePrefs() override {
    if (_cli_batch && _in_cli) { _batch_dirty = true; return; }
    _batch_dirty = false;
    noteSaved(SAVE_PREFS, _store->savePrefs(_prefs, sensors.node_lat, sensors.node_lon));
  }
  // A save the flash didn't take (full): the listener says so, a CLI command
  // under way answers with an error (MyMeshCli.h).
  void noteSaveFailed();
  // Bluetooth on/off as the user left it (NodePrefs::ble_off), kept over reboots.
  void rememberBle(bool on) {
    if (_prefs.ble_off == (on ? 0 : 1)) return;
    _prefs.ble_off = on ? 0 : 1;
    savePrefs();
  }
  void saveRTCTime() { _store->saveRTCTime(); }
  // The clock set (the app, the CLI, Settings), saved at once so a restart
  // doesn't bring back the old time from /rtc_save.
  void setClock(uint32_t utc);
  void contactsNoLaterThanNow(bool impossible);
  static const uint32_t APP_CLOCK_BACK_MAX = 3600;   // how far back the app may set it
  // Contact updates (new adverts, path/lastmod changes) are lazily debounced
  // (see dirty_contacts_expiry) to avoid wearing flash on every packet --
  // under regular mesh traffic the timer keeps getting re-armed, so it can
  // stay pending for the device's whole uptime. CMD_REBOOT already flushes
  // this before rebooting; UITask::shutdown() (low-battery auto-shutdown,
  // long-press power-off) needs the same flush or a whole session's worth
  // of learned contacts can be lost.
  void flushDirtyContacts() {
    if (dirty_contacts_expiry || dirty_paths_expiry) saveContacts();
  }
  // A key press / touch: the lazy contacts write waits until the user pauses.
  void noteUserInput() { _last_input_ms = millis(); }
  DataStore* getDataStore() const { return _store; }
  void applyApc();   // (re)initialise Adaptive Power Control from prefs
  // Adaptive Power Control is suppressed while repeating: a repeater wants full,
  // consistent TX power for relay reach, and its feedback sources (own ACKs /
  // own flood echoes) don't fire on forwarded traffic anyway. applyApc() then
  // pins power to the ceiling.
  bool apcActive() const { return _prefs.tx_apc && !repeating(); }
  // Relaying now: the user's switch, but at rest while an SOS runs or in Kid Mode.
  bool repeating() const { return _prefs.client_repeat && !_repeat_rest && !kidModeActive(); }
  void restRepeater(bool rest) { _repeat_rest = rest; }   // the caller applies the radio (rptctl::rest)

#if FEAT_KID_MODE
  bool kidModeActive() const;
  uint8_t kidAllowedChannel(ChannelDetails* out = nullptr) const;
  bool kidChannelValid() const { return kidAllowedChannel() != NodePrefs::NO_CHANNEL; }
  bool kidChannelAllowed(int idx) const;
  bool setKidChannel(int slot);
  void kidTeardown();
  int offlineQueueLen() const { return offline_queue_len; }
#else
  static constexpr bool kidModeActive() { return false; }
  static constexpr bool kidChannelAllowed(int) { return true; }
#endif

  // True when the optional repeater radio profile is a valid LoRa config for
  // this radio (freq bounds come from the chip's own validated range).
  bool repeaterProfileValid() const {
    float lo, hi; radio_driver.getFreqBounds(lo, hi);
    return isValidRepeaterProfile(_prefs.repeater_freq, _prefs.repeater_bw, _prefs.repeater_sf, _prefs.repeater_cr, lo, hi);
  }
  // The radio is on that profile now, and the frequency it's on.
  bool onRepeaterProfile() const { return repeating() && _prefs.repeater_use_profile && repeaterProfileValid(); }
  float radioFreq() const { return onRepeaterProfile() ? _prefs.repeater_freq : _prefs.freq; }
  // Load the radio with the correct params for the current mode: the repeater
  // profile when relaying with a valid dedicated profile, otherwise the
  // companion's own params. Single source of truth, used at boot and whenever
  // the repeater toggle / network / profile changes.
  void applyRepeaterRadio();
  void applyRadioPrefs();   // every radio setting, on a chip freshly set up

  // Sets this device's own default scope (Settings > Radio > Scope, and the
  // app's CMD_SET_DEFAULT_FLOOD_SCOPE) from a single typed region name.
  // Keeps default_scope_name/default_scope_key in sync (legacy fields, inert
  // once /scopes1 exists -- see ScopeList.h) *and* finds-or-creates a
  // matching entry in the shared scope list, marking it default -- so a
  // scope set remotely by the app shows up as a real, named entry on the
  // device's own list too, not just in the two legacy fields. Empty name
  // clears the default back to list index 0 ("*"). Calls
  // rebuildRepeatScopes() and persists the list.
  bool setPrimaryScope(const char* name);   // false: list full, default unchanged

  // Mirrors the list's current default entry back into the legacy
  // NodePrefs::default_scope_name/key pair. Those two fields are the only
  // shape CMD_GET_DEFAULT_FLOOD_SCOPE can report, so any on-device change to
  // which entry is default (or a rename/delete that moves it) has to refresh
  // them -- otherwise the app keeps showing, and re-sending, a scope the
  // device stopped using. Callers persist prefs themselves.
  void syncLegacyDefaultScope();

  // Rebuilds repeat_scopes[]/repeat_scope_count from the scope list's current
  // default entry (slot 0) plus repeat_extra_scope_mask (Tools > Repeater >
  // Extra scopes -- a toggle over the same list). Call after loading prefs +
  // the scope list at boot and whenever either scope setting is edited.
  void rebuildRepeatScopes();

  // The shared named-scope list (Settings > Radio > Scope). Read-only outside
  // MyMesh -- edits go through setPrimaryScope()/addScope()/setChannelScope()/
  // setDefaultScope() so repeat_scopes[]/persistence stay in sync.
  const ScopeList& scopeList() const { return _scope_list; }
  // Force the scope of the NEXT sends to list index idx (0 = "*", unscoped),
  // beating the app's send_scope/send_unscoped and a channel's own pick, until
  // clearOneShotScope(). Bracket a synchronous send with these -- used by Live
  // Share so its [LOC] posts can go to a different region than the chat does.
  void setOneShotScope(uint8_t idx) { _oneshot_scope = _scope_list.key(idx); _oneshot_scope_on = true; }
  void clearOneShotScope() { _oneshot_scope_on = false; }
  // Adds a new named entry (see ScopeList::add()), persists the list, and
  // returns its list index (0 if the name's empty or the list's full).
  uint8_t addScope(const char* name);
  // Renames list index idx (1..count; a no-op for 0/"*" or an empty name),
  // re-deriving its key (a scope's key is purely a hash of its name) and
  // persisting the list.
  void renameScope(uint8_t idx, const char* name);
  // Removes list index idx (1..count; a no-op for 0/"*"), persists the list,
  // fixes up repeat_extra_scope_mask, and clears any channel's ch_scope_idx
  // that pointed at it (shift-and-clamp, matching ScopeList::remove()).
  void removeScope(uint8_t idx);
  // Marks list index idx as the default (used for DMs, the repeater's primary
  // slot and every channel left on "Default"). Persists the list and rebuilds
  // repeat_scopes[].
  void setDefaultScope(uint8_t idx);
  // Sets channel_idx's own scope-list pick (0 = "*", NodePrefs::CH_SCOPE_DEFAULT
  // = follow the default). The caller saves the prefs.
  void setChannelScope(uint8_t channel_idx, uint8_t idx);
  // The list index channel_idx sends in, its "follow the default" resolved.
  uint8_t channelScope(uint8_t channel_idx) const {
    uint8_t ci = channel_idx < NodePrefs::MAX_SCOPED_CHANNELS ? _prefs.ch_scope_idx[channel_idx]
                                                              : NodePrefs::CH_SCOPE_DEFAULT;
    return ci == NodePrefs::CH_SCOPE_DEFAULT ? _scope_list.default_idx : _scope_list.clamp(ci);
  }

  bool isAckPending(uint32_t expected_ack) const {
    if (expected_ack == 0) return false;   // 0 marks an empty/cleared slot, not a real ACK
    for (int i = 0; i < EXPECTED_ACK_TABLE_SIZE; i++)
      if (expected_ack_table[i].ack != 0 && expected_ack_table[i].ack == expected_ack) return true;
    return false;
  }

#if ENV_INCLUDE_GPS == 1
  // The GPS settings to the sensors: the pause between acquisitions (0 =
  // always on) before the on/off, as upstream's CommonGpsPrefs::apply() does,
  // but through the sensor manager's settings, which keep a live consumer's
  // hold on the GPS (EnvironmentSensorManager::applyGpsKeepAwake()).
  void applyGpsPrefs() {
    char interval_str[12];
    snprintf(interval_str, sizeof(interval_str), "%lu", (unsigned long)_prefs.gps_interval);
    sensors.setSettingValue("gps_interval", interval_str);
    CommonGpsPrefs* gp = _prefs.getGpsPrefs();
    gp->applyGuardReference(sensors);
    uint32_t first_fix;
    LocationProvider* loc = sensors.getLocationProvider();
    if (loc && gp->getFirstFixTimeout(first_fix)) loc->setFirstFixTimeout(first_fix);
    sensors.setSettingValue("gps", _prefs.gps_enabled ? "1" : "0");
  }
#endif

  // A send queued or contacts due to be written: not the time to doze.
  bool hasPendingWork() const;
  bool hasQueuedSends() const { return _mgr->getOutboundTotal() > 0; }   // due or not yet
  // Frames for the app made one a loop() pass -- the contact list, the live
  // view's bands: a frontend that idles between passes keeps them short.
  bool appFramesPending() const;

  // Number of auto-replies sent since boot (DM + channel + room). Shown on BotScreen.
  uint16_t botReplyCount() const { return _bot_reply_count; }
  const BotLog& botLog() const { return _bot_log; }   // the recent replies (ESP32)

  // Whether a "!gps fix" request is acquiring/averaging right now -- used by
  // UITask's GPS duty-cycle "is anything live using GPS right now" check, so
  // the scheduler doesn't nap GPS out from under an in-flight bot request.
  bool isGpsFixPending() const { return _loc_fix.active; }

private:
  void setBotInbound(const mesh::Packet* pkt, const ContactInfo* sender);   // for {path} {snr} {dist} !path !snr !dist
  const ContactInfo* botContactByName(const char* name);
  bool botActionsFrom(const ContactInfo* c) const;   // bot_actions_scope
  void tryBotReplyDM(const ContactInfo& from, const char* text, uint8_t hops);
  int botChSlotFor(uint8_t channel_idx) const;   // the channel bot answering there, -1 none
  void tryBotReplyChannel(uint8_t channel_idx, const char* text, uint8_t hops);
  void tryBotReplyRoom(const ContactInfo& from, const uint8_t* sender_prefix, const char* text, uint8_t hops);
  bool tryBotCommand(const ContactInfo& from, const char* text, uint8_t hops);          // DM commands
  bool tryBotChannelCommand(uint8_t channel_idx, const char* text, uint8_t hops);       // channel commands
  bool tryBotRoomCommand(const ContactInfo& from, const uint8_t* sender_prefix, const char* text, uint8_t hops); // room commands
  bool botGapPassed(unsigned long last) const;   // the Reply gap since a channel / room reply
  bool botCommandReply(const char* cmd, const char* arg, const char* arg2, bool actions_allowed, uint16_t cmd_off, uint8_t hops, uint32_t ts, char* out, int out_len, const char* sender_name);  // one command → reply text
  int  botScanCommands(const char* body, uint8_t hops, uint32_t ts, char* out, int out_len, const char* sender_name, bool actions_allowed, uint16_t cmd_off); // scan "!word"s → combined reply, returns count
  // !gps fix -- single-shot "wait for a stabilised GPS fix, then push a follow-up
  // message" action. botCommandReply() only sets _locfix_requested (it doesn't know
  // the destination); the tryBot*Command() wrappers call startLocFix() with the
  // destination they each already have, but only once the immediate ack actually
  // sent (so a throttled/suppressed ack never starts a fix nobody will hear about).
  void tickLocFix();     // ticked every loop() while _loc_fix.active
  void startLocFix(uint8_t dest_type, const uint8_t* pub_key, uint8_t channel_idx);
  void sendLocFixResult(const char* msg);
  static bool isLocFixReady(LocationProvider* loc);   // HDOP if the provider has it, else satellite count
  bool botTriggerMatches(const char* trigger, const char* body, bool allow_wildcard) const;
  bool botInQuietHours() const;               // true when auto-replies should stay silent
  bool botDmAllowed(const uint8_t* pubkey);   // per-contact DM throttle: ok to reply?
  void botDmRecord(const uint8_t* pubkey);    // remember we just replied to this contact
  // DM allow-list gate (bot_dm_scope): true unless scope is favourites-only
  // and `from` isn't starred. Shared by the DM trigger-reply and command paths.
  bool botDmSenderAllowed(const ContactInfo& from) const;
  // Resolves a room post's signed author prefix to a display name for {name};
  // falls back to a generic label when the poster isn't a known contact.
  void botRoomSenderName(const uint8_t* sender_prefix, char* out, int out_len);
  // Splits a channel message's leading "SenderName: " text convention off its
  // body, for the {name} placeholder and to match triggers/commands against
  // the body only. `*msg_out` points into `text` (no copy); `sender_name`
  // defaults to "someone" if there's no ": " separator.
  void botChannelSenderSplit(const char* text, char* sender_name, int sender_name_len, const char** msg_out);
  void noteSos(const uint8_t* pub_key, const char* name, const char* body, bool verified, bool known, bool fresh = true);
  bool isOpenChannel(const ChannelDetails& ch) const;

  void writeOKFrame();
  void writeErrFrame(uint8_t err_code);
  void writeDisabledFrame();
  bool keyBackupAllowed(bool built_in, const char* pin, int pin_len);
public:
  // The command being answered came over a USB cable (what WiFi passwords' backup asks).
  bool commandOverUsb() const {
    if (_remote_cli || _cli_serial) return false;
#if FEAT_SD_BACKUP
    if (commandFromDevice()) return false;
#endif
    return _serial->replyOverUsb();
  }
  // Who may be told a password kept for another node or network: the cable,
  // the physical USB serial rescue CLI, or the device's own backup.
  bool commandTrusted() const {
    if (_remote_cli) return false;
    if (_cli_serial) return true;
#if FEAT_SD_BACKUP
    if (commandFromDevice()) return true;
#endif
    return commandOverUsb();
  }
  bool handleRescueCommand(const char* text, char* reply);
#if FEAT_SD_BACKUP
  // The device asking itself: its own backup (MyMeshBackup.h), as trusted as the cable.
  bool commandFromDevice() const { return _cli_local; }
  // MyMeshBackup.h: the device as the configurator's backup (its inner JSON;
  // secrets: also the identity key and WiFi passwords), and one put back.
  bool backupWrite(jsonw::Writer& w, bool secrets, bkfile::Report& rep);
  void backupRestore(const jsonr::Value& d, uint32_t parts, bkfile::Report& rep);
#endif
private:
#if FEAT_SD_BACKUP
  bool _cli_local = false;
  struct BkScratch;
  BkScratch* _bk = nullptr;   // while a save or restore runs
  bool bkWrite(jsonw::Writer& w, bool secrets, bkfile::Report& rep);
  void bkRestore(const jsonr::Value& d, uint32_t parts, bkfile::Report& rep);
  void bkRun(const char* cmd, char* reply);
  bool bkGet(const char* cmd, char* out, size_t n);
  bool bkPut(const char* cmd, const char* label, bkfile::Report& rep);
  int  bkList(const char* key, char* out, size_t cap);
  void bkSetList(const char* key, const jsonr::Value& want, bkfile::Report& rep);
  void bkSettings(jsonw::Writer& w, bkfile::Report& rep);
#endif
  void writeContactRespFrame(uint8_t code, const ContactInfo &contact);
  int contactFrameBody(uint8_t* out, const ContactInfo &contact);   // RESP_CODE_CONTACT's bytes after the code
  uint8_t addUpdateContact(const uint8_t* frame, int len);         // CMD_ADD_UPDATE_CONTACT's: 0 or an error code
  uint8_t importIdentityKey(const uint8_t key[64]);                 // CMD_IMPORT_PRIVATE_KEY's: 0 or an error code
  void updateContactFromFrame(ContactInfo &contact, uint32_t& last_mod, const uint8_t *frame, int len);
  void addToOfflineQueue(const uint8_t frame[], int len);
  int getFromOfflineQueue(uint8_t frame[]);
  int getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]) override { 
    return _store->getBlobByKey(key, key_len, dest_buf);
  }
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], int len) override {
    return _store->putBlobByKey(key, key_len, src_buf, len);
  }

  void checkCLIRescueCmd();
  bool cliRadioCommand(const char* command, char* reply, int n);
#if ENV_INCLUDE_GPS == 1
  bool cliGpsCommand(const char* command, char* reply, int n);
#endif
  bool handleCommand(const char* text, uint32_t sender_timestamp, char* reply);
  void checkSerialInterface();
  bool isValidClientRepeatFreq(uint32_t f) const;
#if FEAT_ROUTES
  void handleRouteCommand(const uint8_t* frame, size_t len);   // MyMeshRoutes.h
#endif
  void handleLangCommand(const uint8_t* frame, size_t len);    // MyMeshLang.h
  void handleTrailCommand(const uint8_t* frame, size_t len);   // MyMeshTrail.h
#ifdef ENABLE_SCREENSHOT
  void handleScreenshotRequest(bool rle, bool has_last, bool delta);
  void shotPump();   // the frame going out, as much as the link takes a pass (MyMeshScreenshot.h)
  bool shotPending() const;
  void sendScreenshotResponse(uint8_t displayType, uint8_t rotation, uint16_t width, uint16_t height,
                              const uint8_t* buffer, uint32_t bufferSize);
#endif

  // helpers, short-cuts
  void saveChannels() { noteSaved(SAVE_CHANNELS, _store->saveChannels(this)); }
  void saveScopes() { if (_store) noteSaved(SAVE_SCOPES, _store->saveScopeList(_scope_list)); }
  bool saveContacts();   // false: not saved, and tried again later

  // What the flash didn't take is still in RAM: tried again a minute later,
  // then after twice as long each time, up to an hour (each try writes flash).
  enum : uint8_t { SAVE_PREFS = 1, SAVE_CHANNELS = 2, SAVE_SCOPES = 4, SAVE_CONTACTS = 8 };
  static const uint32_t SAVE_RETRY_MIN_MS = 60000, SAVE_RETRY_MAX_MS = 3600000;
  static const uint32_t SAVE_FAILED_SAY_MS = 600000;   // told again after this long at the soonest
  uint8_t _unsaved = 0;
  uint32_t _save_retry_ms = SAVE_RETRY_MIN_MS;
  unsigned long _save_retry_at = 0;
  bool _save_failed = false;   // since the CLI command under way began
  uint32_t _save_failed_said = 0;
  void noteSaved(uint8_t what, bool ok);
  void retrySaves();

  DataStore* _store;
  NodePrefs _prefs;
  uint32_t pending_login;
  uint32_t ui_pending_login;  // like pending_login, but triggered by on-device UI instead of BLE/USB app
  char pending_login_pw[16];  // password of the in-flight app/USB login, persisted on success for ADV_TYPE_ROOM (see saveRoomPassword)
  uint32_t ui_pending_admin_reply;  // pub_key prefix of the contact AdminScreen's sendAdminCommand() is awaiting a CLI reply from
  char _admin_tag = 0;          // the last command's prefix letter (sendAdminCommand)
  bool _admin_tagged = false;   // ... if it went with one
  uint32_t pending_status;
  uint32_t pending_telemetry, pending_discovery;   // pending _TELEMETRY_REQ
  uint32_t _ui_discovery = 0;                       // sendPathDiscovery()'s, answered to _discover_cb
  static const int UI_DISC_KEEP = 6;
  uint32_t _ui_disc_sent[UI_DISC_KEEP] = {};        // the last ones sent: a late reply is dropped, not taken as the route
  uint8_t  _ui_disc_next = 0;
  DiscoverCallback _discover_cb = nullptr;
  uint32_t _ui_request = 0;                         // sendUiRequest()'s tag, and whose key it begins with
  uint8_t  _ui_request_key[4] = {};
  AnswerCallback _answer_cb = nullptr;
  int sendDiscoveryReq(ContactInfo& recipient, uint32_t& tag, uint32_t& est_timeout);
  uint32_t pending_req;   // pending _BINARY_REQ
  BaseSerialInterface *_serial;
  Listener* _listener;

  // A contact list on its way (CMD_GET_CONTACTS), one for each link that asked:
  // an app on Bluetooth and a tool on USB each get theirs, and the phone's
  // CMD_APP_START on connecting stops only its own. One shared list once ended
  // the other link's in the middle: it never got its RESP_CODE_END_OF_CONTACTS.
  struct ContactListing {
    ContactsIterator it{0};
    uint32_t since = 0;         // the 'since' filter
    uint32_t most_recent = 0;   // for the RESP_CODE_END_OF_CONTACTS frame
    int target = -1;            // the link (MultiSerialInterface), -1 with one
    bool active = false;
  };
  static const int CONTACT_LISTINGS = 4;   // MultiSerialInterface's MAX_INTERFACES
  ContactListing _listings[CONTACT_LISTINGS];
  uint8_t _listing_turn = 0;   // the next to send a contact, in turn
  ContactListing* listingOf(int target);
  bool anyListing() const;
  // "optsall" on its way (MyMeshCli.h), one for each link that asked.
  struct OptsStream {
    int target = -1;           // the link, as ContactListing's
    int16_t next = 0;          // the next "optsat"
    int16_t keys = 0;          // sent so far
    char tag[4] = "";          // "xx|", or none
    char value_of[32] = "";    // the key just sent, its value next
    bool active = false;
  };
  static const int OPTS_FRAMES_PER_LOOP = 8;   // USB takes them as they come: the loop goes on between
  OptsStream _opts_streams[CONTACT_LISTINGS];
  void optsPump();
  bool optsNextFrame(OptsStream& s);
  uint32_t _active_ble_pin;
  bool _cli_rescue;
  // The CLI batch (savePrefs above): open, inside a CLI command, a save held
  // back, and when it closes by itself should the page go quiet mid-way.
  bool _cli_batch = false, _in_cli = false, _batch_dirty = false;
  bool cliCommand(const char* command, char* reply, int n);   // handleCliCommand() without its check of the saves
  bool _remote_cli = false;
  bool _cli_serial = false;
  // A flag up for as long as a scope runs: inside a CLI command, a remote one.
  struct FlagScope {
    bool& flag;
    explicit FlagScope(bool& f) : flag(f) { flag = true; }
    ~FlagScope() { flag = false; }
  };
  unsigned long _batch_until = 0;
  static const uint32_t CLI_BATCH_IDLE_MS = 5000;
  void endCliBatch() { _cli_batch = false; if (_batch_dirty) savePrefs(); }
  int8_t _apc_cur_dbm;       // APC current TX power (≤ tx_power_dbm ceiling) when tx_apc on
  float _apc_margin_ewma;    // APC smoothed reverse-link SNR margin above the SF demod floor
  uint8_t _apc_fail_count;   // APC consecutive lost-confirmation count (graduated ramp-up)
  uint8_t _apc_flood_hash[MAX_HASH_SIZE];  // hash of the channel/flood send awaiting a repeater echo
  uint16_t _apc_flood_len;                 // its payload length — cheap pre-filter before hashing
  uint32_t _apc_flood_deadline;            // echo-wait deadline for that send
  bool _apc_flood_pending;                 // a tracked flood send is awaiting its echo
  // UI "relayed into mesh" tracker for channel sends — independent of APC. A small
  // ring so a quick burst of channel sends are each tracked (not just the latest).
  // Hashing on receive only runs while at least one slot is pending, so the hot
  // flood-recv path is untouched otherwise.
  static const int RELAY_RING = 4;
  struct RelaySlot {
    uint8_t  hash[MAX_HASH_SIZE];
    uint16_t len;
    uint32_t deadline;
    uint32_t seq;
    bool     pending;
  };
  RelaySlot _relay[RELAY_RING];
  int      _relay_head;        // next ring slot to overwrite
  int      _relay_active;      // number of slots currently pending (cheap gate)
  uint32_t _relay_seq;         // monotonic id counter for tracked sends
  uint32_t _last_relay_seq;    // seq of the most recent tracked send (for the UI to record)
  bool send_unscoped;   // force un-scoped flood (instead of using send_scope)
  char cli_command[80];
  char reply_buf[166];
  uint8_t app_target_ver;
  uint8_t *sign_data;
  uint32_t sign_data_len;
  uint32_t sign_data_cap;   // what the malloc got: at most MAX_SIGN_DATA_LEN
  unsigned long dirty_contacts_expiry;
  unsigned long dirty_paths_expiry = 0;   // only paths changed: written later (not pending work)
  unsigned long _last_input_ms = 0;
  unsigned long _last_rtc_save_ms = 0;
  bool _path_same = false;                // onContactPathRecv(): the path heard is the one held
  bool _path_kept = false;                // onContactPathRecv(): a kept route, the path heard is dropped
  unsigned long _bot_last_ch_reply_ms[NodePrefs::BOT_CH_SLOTS];   // each channel bot's own gap
  unsigned long _bot_last_room_reply_ms;
  unsigned long _next_auto_advert_ms;
  unsigned long _last_auto_advert_ms = 0;
  uint32_t _auto_advert_sec = UINT32_MAX;   // the interval _next_auto_advert_ms was set with
  bool _repeat_rest = false;                // restRepeater()
  bool _auto_advert_held = false;           // holdAutoAdvert(): an SOS runs (MAX: not yet)

  // Per-contact DM reply throttle: a small ring of the most recent recipients so
  // one chatty contact can't be spammed while a different sender is still served.
  struct BotReplyLog { uint8_t key[4]; unsigned long t_ms; bool used; };
  static const int BOT_DM_LOG_SIZE = 8;
  BotReplyLog _bot_dm_log[BOT_DM_LOG_SIZE];
  uint16_t    _bot_reply_count;   // total auto-replies sent since boot
  BotLog      _bot_log;

  // !gps fix state -- one global slot (one physical GPS): botCommandReply()
  // rejects a second request outright while one is active, so this never
  // needs to be an array. See tickLocFix()/startLocFix() in MyMeshBot.h.
  // Readiness: HDOP (tenths, lower=better) when the provider exposes it --
  // 20 == HDOP 2.0, the usual "good fix" cutoff -- else satellite count as a
  // cruder fallback (see LocationProvider::getHDOP()'s -1 = "not available").
  static const int LOCFIX_MAX_HDOP = 20;
  static const int LOCFIX_MIN_SATS = 8;            // readiness threshold (HDOP-less fallback)
  static const uint32_t LOCFIX_AVERAGE_MS = 10000;  // once ready, keep averaging this long
  static const uint32_t LOCFIX_TIMEOUT_MS = 90000;  // hard stop covering both phases
  enum { LOCFIX_DEST_CONTACT = 0, LOCFIX_DEST_CHANNEL = 1 };  // CONTACT covers DM and room alike (both reply via sendMessage)
  struct PendingLocFix {
    bool     active;
    uint32_t deadline_ms;
    uint32_t averaging_until_ms; // 0 while still acquiring; set once the sat threshold is first met
    double   sum_lat, sum_lon;
    int      sample_count;
    uint8_t  dest_type;
    uint8_t  pub_key[PUB_KEY_SIZE];  // dest_type == LOCFIX_DEST_CONTACT
    uint8_t  channel_idx;            // dest_type == LOCFIX_DEST_CHANNEL
  };
  PendingLocFix _loc_fix;
  bool _locfix_requested;   // transient: set by botCommandReply() when "!gps fix" was
                            // seen this scan, cleared by the tryBot*Command() wrapper
  uint32_t _locfix_requested_timeout_ms;  // "!gps fix [seconds]" override, see startLocFix()

  // Deferred bot actions (!gps on|off, !buzz, !advert, !gpio1..4 on|off) --
  // botCommandReply() only records what was requested; the actual hardware/
  // radio side effect happens in applyPendingBotActions(), called by the
  // tryBot*Command() wrappers only once quiet-hours/cooldown/per-contact
  // throttle have passed and the ack actually sent. Otherwise those gates
  // would only suppress the reply text while the action fired unconditionally
  // on every matching message (e.g. !buzz still buzzing during quiet hours,
  // or an unthrottled !advert flooding the mesh). Mirrors the _locfix_requested
  // pattern above; resetPendingBotActions() is the throttled/aborted-path
  // twin of applyPendingBotActions().
  bool _bot_gps_action_pending;
  bool _bot_gps_action_on;
  int  _bot_buzz_action_secs;    // 0 = no !buzz requested this scan
  bool _bot_advert_action_pending;
  int8_t _bot_gpio_action[4];    // per pin: -1 none requested, 0 off, 1 on
  void applyPendingBotActions();
  void resetPendingBotActions();

  TransportKey send_scope;
  TransportKey _oneshot_scope;      // see setOneShotScope()
  bool         _oneshot_scope_on = false;

  // The shared named-scope list backing Settings > Radio > Scope, the
  // channel context menu's Scope: row, and Tools > Repeater > Extra scopes.
  // Loaded once at boot (see begin()) via DataStore::loadScopeList(), kept in
  // sync with /scopes1 by every mutator above.
  ScopeList _scope_list;

  // Runtime-only (not persisted) cache of scopes accepted by repeat_scope_only:
  // slot 0 is the scope list's current default entry (if not "*"), the rest
  // are derived from repeat_extra_scope_mask's set bits. Rebuilt by
  // rebuildRepeatScopes() (see the public section below) whenever either
  // scope setting changes.
  static const uint8_t MAX_REPEAT_SCOPES = 4;
  TransportKey repeat_scopes[MAX_REPEAT_SCOPES];
  uint8_t repeat_scope_count;

  uint8_t cmd_frame[MAX_FRAME_SIZE + 1];
  uint8_t out_frame[MAX_FRAME_SIZE + 1];
  CayenneLPP telemetry;

  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];

    bool isChannelMsg() const;
  };
  int offline_queue_len;
  Frame offline_queue[OFFLINE_QUEUE_SIZE];

  struct AckTableEntry {
    unsigned long msg_sent;
    uint32_t ack;
    ContactInfo* contact;
  };
  AckTableEntry expected_ack_table[EXPECTED_ACK_TABLE_SIZE]; // circular table
  int next_ack_idx;

  #define ADVERT_PATH_TABLE_SIZE   32   // upstream's 16; ours also lists nodes not added (Nodes)
  AdvertPath advert_paths[ADVERT_PATH_TABLE_SIZE]; // circular table

  #define DISCOVER_RESULTS_MAX 16
  DiscoverResult  _discover_results[DISCOVER_RESULTS_MAX];
  int             _discover_count;
  uint32_t        _pending_node_discover_tag;
  unsigned long   _pending_node_discover_until;

  // Dedup for NODE_DISCOVER_RESP copies heard more than once: the responder's
  // zero-hop direct copy and a re-flooded copy relayed by another repeater
  // carry different packet hashes, so the mesh duplicate filter passes both.
  // Keyed by (tag, responder pubkey prefix) with a short expiry — covers both
  // the standalone on-device scan and responses forwarded to the app (which
  // would otherwise list the same repeater twice).
  #define DISCOVER_SEEN_MAX 16
  struct DiscoverSeen { uint32_t tag; uint8_t pk[6]; unsigned long until; };
  DiscoverSeen _disc_seen[DISCOVER_SEEN_MAX];
  uint8_t      _disc_seen_head;
  bool isDupDiscoverResp(uint32_t tag, const uint8_t* pub_key);   // records when new

  // ── Ping/Trace state ──────────────────────────────────────────────────────
  PingResult _ping_results[PING_RESULT_MAX];
  PingCallback _ping_callback;
};

#if defined(MESH_IN_PSRAM) && defined(ESP32)
extern MyMesh& the_mesh;   // allocated in PSRAM, see main.cpp
#else
extern MyMesh the_mesh;
#endif
