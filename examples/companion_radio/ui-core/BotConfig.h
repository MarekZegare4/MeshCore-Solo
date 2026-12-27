#pragma once
// The auto-reply bot's settings as a table the frontends render (ui-new's
// Tools > Bot, ui-lvgl's Bot screen). The bot itself runs in MyMesh; these
// are only its NodePrefs fields, grouped by where it answers: a channel, a
// room server, direct messages, plus quiet hours.
//
// Row kinds: switches (a uint8_t flag), text (trigger / reply, with a
// capacity), a target (channel / room: a picker in the frontend), an hour
// (quiet from / to; equal hours = quiet hours off), a list of the commands a
// target answers (a mask over botcmd::, a list popup in the frontend).

#include "../TextFit.h"
#include "BotCommands.h"

namespace botcfg {

// Log: the bot's recent replies (the_mesh.botLog()), where there's the
// memory for them (BOT_LOG, BotLog.h). A tab of its own, no setting rows.
#ifdef BOT_LOG
enum Tab : uint8_t { TAB_CHANNEL, TAB_ROOM, TAB_DIRECT, TAB_OTHER, TAB_LOG, TAB_COUNT };
static const char* const TAB_LABELS[TAB_COUNT] = { TRN("Channel"), TRN("Room"), TRN("Direct"), TRN("Other"), TRN("Log") };
static bool isLog(int tab) { return tab == TAB_LOG; }
#else
enum Tab : uint8_t { TAB_CHANNEL, TAB_ROOM, TAB_DIRECT, TAB_OTHER, TAB_COUNT };
static const char* const TAB_LABELS[TAB_COUNT] = { TRN("Channel"), TRN("Room"), TRN("Direct"), TRN("Other") };
static bool isLog(int) { return false; }
#endif

enum Kind : uint8_t { ENABLE_DM, DM_SCOPE, COMMANDS_DM, ALLOWED_DM, ACTIONS_DM, TRIGGER_DM, REPLY_DM,
                      ENABLE_CH, CHANNEL, COMMANDS_CH, ALLOWED_CH, ACTIONS_CH, TRIGGER_CH, REPLY_CH,
                      ENABLE_ROOM, ROOM, COMMANDS_ROOM, ALLOWED_ROOM, ACTIONS_ROOM, TRIGGER_ROOM, REPLY_ROOM,
                      QUIET_FROM, QUIET_TO, ACTIONS_SCOPE, POS_SCOPE, GAP, CH_SLOT };

// Which of the two channel bots (NodePrefs::botCh()) the Channel tab's rows
// are about: its first row (CH_SLOT) switches it. Kept across visits.
static uint8_t s_ch_slot = 0;
static const char* const CH_SLOT_LABELS[NodePrefs::BOT_CH_SLOTS] = { TRN("Bot 1"), TRN("Bot 2") };

// hint: a one-line explanation for frontends with room for it.
struct Row { Kind kind; const char* label; const char* hint; };

static const Row CHANNEL_ROWS[] = {
  { CH_SLOT,     TRN("Bot"),      TRN("Two, each its own") },
  { ENABLE_CH,   TRN("Enable"),   TRN("Answer on its channel") },
  { CHANNEL,     TRN("Channel"),  nullptr },
  { COMMANDS_CH, TRN("Commands"), TRN("!ping, !help, ...") },
  { ALLOWED_CH,  TRN("Allowed"),  TRN("Which ones it answers") },
  { ACTIONS_CH,  TRN("Actions"),  TRN("!gps, !gpio (this device)") },
  { TRIGGER_CH,  TRN("Trigger"),  TRN("Reply trigger; * = any") },
  { REPLY_CH,    TRN("Reply"),    TRN("{name} {loc} {time} ...") },
};
static const Row ROOM_ROWS[] = {
  { ENABLE_ROOM,   TRN("Enable"),   TRN("Answer in one room server") },
  { ROOM,          TRN("Room"),     nullptr },
  { COMMANDS_ROOM, TRN("Commands"), TRN("!ping, !help, ...") },
  { ALLOWED_ROOM,  TRN("Allowed"),  TRN("Which ones it answers") },
  { ACTIONS_ROOM,  TRN("Actions"),  TRN("!gps, !gpio (this device)") },
  { TRIGGER_ROOM,  TRN("Trigger"),  TRN("Reply trigger; * = any") },
  { REPLY_ROOM,    TRN("Reply"),    TRN("{name} {loc} {time} ...") },
};
static const Row DIRECT_ROWS[] = {
  { ENABLE_DM,   TRN("Enable"),   TRN("Answer direct messages") },
  { DM_SCOPE,    TRN("DM allow"), TRN("Everyone, or favourites only") },
  { POS_SCOPE,   TRN("Position"), TRN("Fav: only favourites get it") },
  { COMMANDS_DM, TRN("Commands"), TRN("!ping, !help, ...") },
  { ALLOWED_DM,  TRN("Allowed"),  TRN("Which ones it answers") },
  { ACTIONS_DM,  TRN("Actions"),  TRN("!gps, !gpio (this device)") },
  { TRIGGER_DM,  TRN("Trigger"),  TRN("Reply trigger; * = any") },
  { REPLY_DM,    TRN("Reply"),    TRN("{name} {loc} {time} ...") },
};
static const Row OTHER_ROWS[] = {
  { QUIET_FROM, TRN("Quiet from"), TRN("No replies in these hours") },
  { QUIET_TO,   TRN("Quiet to"),   TRN("Same hour = always on") },
  { ACTIONS_SCOPE, TRN("Actions by"), TRN("Fav: favourites only (a channel name can be faked)") },
  { GAP,        TRN("Reply gap"),  TRN("On the channel and in the room") },
};

static int rowCount(int tab) {
  switch (tab) {
    case TAB_CHANNEL: return sizeof(CHANNEL_ROWS) / sizeof(Row);
    case TAB_ROOM:    return sizeof(ROOM_ROWS) / sizeof(Row);
    case TAB_DIRECT:  return sizeof(DIRECT_ROWS) / sizeof(Row);
    case TAB_OTHER:   return sizeof(OTHER_ROWS) / sizeof(Row);
    default:          return 0;   // Log
  }
}

static const Row& row(int tab, int idx) {
  switch (tab) {
    case TAB_CHANNEL: return CHANNEL_ROWS[idx];
    case TAB_ROOM:    return ROOM_ROWS[idx];
    case TAB_DIRECT:  return DIRECT_ROWS[idx];
    default:          return OTHER_ROWS[idx];
  }
}

// On / off rows: the flag; nullptr for other kinds.
static uint8_t* flag(NodePrefs* p, Kind k) {
  switch (k) {
    case ENABLE_DM:     return &p->bot_enabled;
    case ENABLE_CH:     return p->botCh(s_ch_slot).enabled;
    case ENABLE_ROOM:   return &p->bot_room_enabled;
    case DM_SCOPE:      return &p->bot_dm_scope;          // 1 = favourites only
    case COMMANDS_DM:   return &p->bot_commands_enabled;
    case COMMANDS_CH:   return p->botCh(s_ch_slot).commands;
    case COMMANDS_ROOM: return &p->bot_commands_room;
    case ACTIONS_DM:    return &p->bot_actions_dm;
    case ACTIONS_CH:    return p->botCh(s_ch_slot).actions;
    case ACTIONS_ROOM:  return &p->bot_actions_room;
    case ACTIONS_SCOPE: return &p->bot_actions_scope;     // 1 = favourites only
    case POS_SCOPE:     return &p->bot_pos_scope;         // 1 = favourites only
    default:            return nullptr;
  }
}

// Allowed rows: the target's mask of commands switched off; nullptr for other kinds.
static uint16_t* cmdOff(NodePrefs* p, Kind k) {
  switch (k) {
    case ALLOWED_DM:   return &p->bot_cmd_off_dm;
    case ALLOWED_CH:   return p->botCh(s_ch_slot).cmd_off;
    case ALLOWED_ROOM: return &p->bot_cmd_off_room;
    default:           return nullptr;
  }
}

// That Allowed row's target has its Actions on: the list shows them.
static bool actionsOn(const NodePrefs* p, Kind k) {
  return (k == ALLOWED_DM ? p->bot_actions_dm : k == ALLOWED_CH ? *p->botCh(s_ch_slot).actions : p->bot_actions_room) != 0;
}

// Text rows: the buffer and its size (incl. NUL); nullptr for other kinds.
static char* text(NodePrefs* p, Kind k, int& cap) {
  switch (k) {
    case TRIGGER_DM:   cap = sizeof(p->bot_trigger);      return p->bot_trigger;
    case REPLY_DM:     cap = sizeof(p->bot_reply_dm);     return p->bot_reply_dm;
    case TRIGGER_CH:   { NodePrefs::BotCh b = p->botCh(s_ch_slot); cap = b.trigger_cap; return b.trigger; }
    case REPLY_CH:     { NodePrefs::BotCh b = p->botCh(s_ch_slot); cap = b.reply_cap;   return b.reply; }
    case TRIGGER_ROOM: cap = sizeof(p->bot_trigger_room); return p->bot_trigger_room;
    case REPLY_ROOM:   cap = sizeof(p->bot_reply_room);   return p->bot_reply_room;
    default:           cap = 0; return nullptr;
  }
}

// All / Fav rows (a flag shown as who, not on / off).
static bool isScope(Kind k)   { return k == DM_SCOPE || k == ACTIONS_SCOPE || k == POS_SCOPE; }
static bool isTrigger(Kind k) { return k == TRIGGER_DM || k == TRIGGER_CH || k == TRIGGER_ROOM; }
static bool isHour(Kind k)    { return k == QUIET_FROM || k == QUIET_TO; }

static uint8_t& hour(NodePrefs* p, Kind k) { return k == QUIET_FROM ? p->bot_quiet_start : p->bot_quiet_end; }
static bool quietOff(const NodePrefs* p) { return p->bot_quiet_start == p->bot_quiet_end; }

// The Reply gap's choices, by NodePrefs::botGapSecs() index; "" ends the list.
static const char* GAP_LABELS[NodePrefs::BOT_GAP_COUNT + 1] = { "10s", "30s", "1m", "5m", "" };

// Placeholders a reply can use: the bot fills {name} / {hops} / {path} / {dist} from the
// message it answers; {loc} / {time} and the sensor ones come from here.
// Most useful first (a frontend short of room shows a prefix).
// A log entry's one-line form: "14:30 Bob: !snr > SNR 6.5dB ...", the time
// local (tz: minutes from UTC); a room / channel entry marked with # / @.
static void logLine(const BotLogEntry& e, int16_t tz, char* out, size_t n) {
  uint32_t t = e.ts + (int32_t)tz * 60;
  const char* mark = e.where == BotLog::CHANNEL ? "#" : e.where == BotLog::ROOM ? "@" : "";
  textfit::fmt(out, n, "%02u:%02u %s%s: %s > %s", (unsigned)(t / 3600 % 24), (unsigned)(t / 60 % 60), mark,
           e.who[0] ? e.who : "?", e.req, e.reply);
}

static const char* const REPLY_PLACEHOLDERS[] = { "{name}", "{hops}", "{path}", "{snr}", "{dist}", "{loc}", "{time}", "{batt}", "{rssi}" };
static const int REPLY_PLACEHOLDER_COUNT = sizeof(REPLY_PLACEHOLDERS) / sizeof(REPLY_PLACEHOLDERS[0]);
static bool replyPlaceholder(const char* ph) {
  for (const char* r : REPLY_PLACEHOLDERS) if (strcmp(r, ph) == 0) return true;
  return false;
}

// Shown value of a text row ("(none)", "(any msg)" for the "*" trigger).
static const char* shownText(const char* t, bool trigger) {
  if (!t[0]) return TR("(none)");
  if (trigger && t[0] == '*' && !t[1]) return TR("(any msg)");   // wildcard / away mode
  return t;
}

// Target names: false when none is set / it no longer exists.
static bool channelName(const NodePrefs* p, char* out, size_t n, int slot = -1) {
  ChannelDetails ch;
  if (!the_mesh.getChannel(*p->botCh(slot < 0 ? s_ch_slot : slot).idx, ch) || !ch.name[0]) return false;
  textfit::copy(out, n, ch.name);
  return true;
}
static bool roomName(const NodePrefs* p, char* out, size_t n) {
  ContactInfo* c = the_mesh.lookupContactByPubKey(p->bot_room_prefix, NodePrefs::FAVOURITE_PREFIX_LEN);
  if (!c || !c->name[0]) return false;
  textfit::copy(out, n, c->name);
  return true;
}
static void setRoom(NodePrefs* p, const uint8_t* pub_key) {
  memcpy(p->bot_room_prefix, pub_key, NodePrefs::FAVOURITE_PREFIX_LEN);
}

}  // namespace botcfg
