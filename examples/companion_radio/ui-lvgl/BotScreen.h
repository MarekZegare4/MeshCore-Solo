#pragma once
#include "../TextFit.h"
// Auto-reply bot settings (Home > Bot) -- ui-new's Tools > Bot. The rows and
// their NodePrefs fields are ui-core/BotConfig.h; the bot runs in MyMesh.
// Tabs Channel / Room / Direct / Other; switches inline, trigger / reply in a
// popup with the keyboard (reply: placeholder buttons above it), channel /
// room from a list popup, quiet hours with - / +, the commands a target
// answers as a list of switches in a popup.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after AdminScreen.h.

namespace botview {

static uint8_t s_tab = botcfg::TAB_CHANNEL;
static int s_row = -1;                 // row a popup is editing
static lv_obj_t* s_hour_lbl = nullptr;
static lv_obj_t* s_allowed_lbl = nullptr;   // the Allowed row's value, behind the popup
static uint8_t s_rooms[32][NodePrefs::FAVOURITE_PREFIX_LEN];

enum : uint8_t { B_MINUS, B_PLUS, B_DONE };

}  // namespace botview

static void onBotTab(lv_event_t* e) {
  s_ui->botTab((int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)));
}
static void onBotRow(lv_event_t* e)    { s_ui->botRow((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onBotSwitch(lv_event_t* e) {
  s_ui->botToggle((int)(uintptr_t)lv_event_get_user_data(e),
                  lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}
static void onBotScope(lv_event_t* e) {
  s_ui->botToggle((int)(uintptr_t)lv_event_get_user_data(e),
                  lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)) == 1);
}
static void onBotCmd(lv_event_t* e) {
  s_ui->botCmd((int)(uintptr_t)lv_event_get_user_data(e), lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}
static void onBotSlot(lv_event_t* e) {   // which channel bot the Channel tab shows
  botcfg::s_ch_slot = (uint8_t)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)) ? 1 : 0;
  s_ui->botTab(botcfg::TAB_CHANNEL);
}
static void onBotGap(lv_event_t* e) {
  s_ui->botGap((int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)));
}
static void onBotPick(lv_event_t* e)   { s_ui->botPick((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onBotHour(lv_event_t* e)   { s_ui->botHour((uint8_t)(uintptr_t)lv_event_get_user_data(e)); }
static void onBotTextKb(lv_event_t* e) { s_ui->botTextDone(lv_event_get_code(e) == LV_EVENT_READY); }
static lv_obj_t* s_chip_ta = nullptr;   // the reply field the chips type into
static void onBotPlaceholder(lv_event_t* e) {
  lv_obj_t* btn = (lv_obj_t*)lv_event_get_target(e);
  if (s_chip_ta) lv_textarea_add_text(s_chip_ta, lv_label_get_text(lv_obj_get_child(btn, 0)));
}
// A placeholder button on `parent` (the reply editor's chips row).
static void botChip(const char* ph, void* parent) {
  if (keysUi()) { kb::padWord(s_chip_ta, ph); return; }   // on the letters' own page
  lv_obj_t* b = lv_button_create((lv_obj_t*)parent);
  lv_obj_set_height(b, 26);
  lv_obj_set_style_pad_hor(b, 7, 0);
  lv_obj_set_style_pad_ver(b, 0, 0);
  lv_obj_set_style_radius(b, theme::RADIUS, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE_2), 0);
  lv_obj_add_event_cb(b, onBotPlaceholder, LV_EVENT_CLICKED, NULL);
  lv_obj_center(label(b, ph, THEME_FONT_SMALL, theme::TEXT));
}
// Placeholder buttons in place of a text entry's title, typing into `ta` (no
// room for another row above the keyboard; the field says what it is).
// botChip() them onto what this returns.
static lv_obj_t* placeholderChips(lv_obj_t* panel, lv_obj_t* ta) {
  s_chip_ta = ta;
  if (keysUi()) return panel;
  lv_obj_t* hdr = lv_obj_get_child(panel, 0);
  lv_obj_set_hidden(lv_obj_get_child(hdr, 0), true);
  lv_obj_t* chips = lv_obj_create(hdr);
  lv_obj_remove_style_all(chips);
  lv_obj_set_size(chips, 240, 28);
  lv_obj_align(chips, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_flex_flow(chips, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(chips, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_gap(chips, 4, 0);
  lv_obj_set_scroll_dir(chips, LV_DIR_HOR);   // swipe for the rest
  lv_obj_set_scrollbar_mode(chips, LV_SCROLLBAR_MODE_OFF);
  return chips;
}
static void onOpenBot(lv_event_t* e) { (void)e; s_ui->showBot(); }

static lv_obj_t* botHourButton(lv_obj_t* parent, const char* text, uint8_t act, bool accent) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_height(b, 40);
  lv_obj_set_flex_grow(b, 1);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_radius(b, theme::RADIUS, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE), 0);
  lv_obj_add_event_cb(b, onBotHour, LV_EVENT_CLICKED, (void*)(uintptr_t)act);
  lv_obj_center(label(b, text, act == botview::B_DONE ? THEME_FONT_BODY : THEME_FONT_LARGE, theme::TEXT));
  if (accent) stylePrimary(b);
  return b;
}

// The open tab's Allowed value: it follows that tab's Actions too.
static void botShowAllowed(NodePrefs* p) {
  for (int i = 0; i < botcfg::rowCount(botview::s_tab); i++) {
    botcfg::Kind k = botcfg::row(botview::s_tab, i).kind;
    uint16_t* off = botcfg::cmdOff(p, k);
    if (!off || !botview::s_allowed_lbl) continue;
    char val[16];
    botcmd::shown(*off, botcfg::actionsOn(p, k), val, sizeof(val));
    pickSet(botview::s_allowed_lbl, val);
  }
}

void UITask::showBot() {
  _screen = SCR_BOT;
  buildBot();
}

void UITask::buildBot() {
  using namespace botview;
  lv_obj_t* body = newScreen(TR("Bot"), true);
  lv_obj_set_style_pad_row(body, 4, 0);
  NodePrefs* p = _prefs;
  if (!p) return;
  uint16_t sent = the_mesh.botReplyCount();
  if (sent > 0 && _header) {   // replies since boot
    lv_obj_t* c = label(_header, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_label_set_text_fmt(c, TR("%u sent"), (unsigned)sent);
    lv_obj_align(c, LV_ALIGN_RIGHT_MID, -theme::PAD, 0);
  }

  static const char* TABS[botcfg::TAB_COUNT + 1];
  for (int i = 0; i < botcfg::TAB_COUNT; i++) TABS[i] = botcfg::TAB_LABELS[i];
  TABS[botcfg::TAB_COUNT] = "";
  lv_obj_t* tabs = segmented(body, TABS, s_tab, lv_pct(100), theme::TAB_H);
  lv_obj_set_style_bg_color(tabs, lv_color_hex(theme::SURFACE), LV_PART_ITEMS);
  lv_obj_add_event_cb(tabs, onBotTab, LV_EVENT_VALUE_CHANGED, NULL);

  lv_obj_t* list = scrollList(body);
  lv_obj_t* g = group(list, nullptr);

  if (botcfg::isLog(s_tab)) {   // the replies, newest first: when and who, then what was asked and answered
    const BotLog& log = the_mesh.botLog();
    lv_obj_set_style_pad_hor(g, theme::PAD, 0);
    lv_obj_set_style_pad_ver(g, 6, 0);
    if (log.count() == 0) label(g, TR("No replies yet"), THEME_FONT_BODY, theme::TEXT_MUTED);
    for (int i = 0; i < log.count(); i++) {
      const BotLogEntry& e = log.at(i);
      const uint32_t t = e.ts + (int32_t)tzMinAt(p, e.ts) * 60;
      static const char* const WHERE[] = { TRN("DM"), TRN("channel"), TRN("room") };
      char hd[64];
      textfit::fmt(hd, sizeof(hd), "%02u:%02u  %s  (%s)", (unsigned)(t / 3600 % 24), (unsigned)(t / 60 % 60),
               e.who[0] ? e.who : "?", i18n::tr(WHERE[e.where < 3 ? e.where : 0]));
      label(g, hd, THEME_FONT_SMALL, theme::TEXT_MUTED);
      lv_obj_t* q = label(g, e.req, THEME_FONT_SMALL, theme::TEXT);
      lv_label_set_long_mode(q, LV_LABEL_LONG_MODE_WRAP);
      lv_obj_set_width(q, lv_pct(100));
      lv_obj_t* a = label(g, "", THEME_FONT_BODY, theme::ACCENT);
      lv_label_set_text_fmt(a, LV_SYMBOL_RIGHT " %s", e.reply);
      lv_label_set_long_mode(a, LV_LABEL_LONG_MODE_WRAP);
      lv_obj_set_width(a, lv_pct(100));
      if (i + 1 < log.count()) lv_obj_set_style_pad_bottom(a, 8, 0);
    }
    return;
  }

  for (int i = 0; i < botcfg::rowCount(s_tab); i++) {
    const botcfg::Row& r = botcfg::row(s_tab, i);
    uint8_t* fl = botcfg::flag(p, r.kind);
    if (fl && !botcfg::isScope(r.kind)) {
      switchRow(g, i18n::tr(r.label), i18n::tr(r.hint), *fl, onBotSwitch, (void*)(uintptr_t)i);
      continue;
    }
    uint16_t* cmd_off = botcfg::cmdOff(p, r.kind);
    const bool gap = r.kind == botcfg::GAP;
    if (r.kind == botcfg::CH_SLOT) {   // Bot 1 | Bot 2, each with its own channel
      static const char* SLOTS[] = { botcfg::CH_SLOT_LABELS[0], botcfg::CH_SLOT_LABELS[1], "" };
      lv_obj_t* row = settingRow(g, i18n::tr(r.label), i18n::tr(r.hint));
      lv_obj_t* seg = segmented(row, SLOTS, botcfg::s_ch_slot, 160, 32);
      lv_obj_align(seg, LV_ALIGN_RIGHT_MID, -4, 0);
      lv_obj_add_event_cb(seg, onBotSlot, LV_EVENT_VALUE_CHANGED, NULL);
      continue;
    }
    lv_obj_t* row = settingRow(g, i18n::tr(r.label), fl || cmd_off || gap || botcfg::isHour(r.kind) ? i18n::tr(r.hint) : nullptr);
    if (gap) {
      lv_obj_t* seg = segmented(row, botcfg::GAP_LABELS, p->bot_gap_idx, 160, 32);
      lv_obj_align(seg, LV_ALIGN_RIGHT_MID, -4, 0);
      lv_obj_add_event_cb(seg, onBotGap, LV_EVENT_VALUE_CHANGED, NULL);
      continue;
    }
    if (fl) {
      static const char* SCOPE[] = { TRN("All"), TRN("Fav"), "" };
      lv_obj_t* seg = segmented(row, SCOPE, *fl ? 1 : 0, 144, 32);
      lv_obj_align(seg, LV_ALIGN_RIGHT_MID, -4, 0);
      lv_obj_add_event_cb(seg, onBotScope, LV_EVENT_VALUE_CHANGED, (void*)(uintptr_t)i);
      continue;
    }
    // Value on the right; tap the row to change it.
    char val[48];
    int cap;
    if (const char* t = botcfg::text(p, r.kind, cap)) snprintf(val, sizeof(val), "%s", botcfg::shownText(t, botcfg::isTrigger(r.kind)));
    else if (r.kind == botcfg::CHANNEL) { if (!botcfg::channelName(p, val, sizeof(val))) textfit::copy(val, sizeof(val), TR("(pick one)")); }
    else if (r.kind == botcfg::ROOM)    { if (!botcfg::roomName(p, val, sizeof(val))) textfit::copy(val, sizeof(val), TR("(pick one)")); }
    else if (cmd_off) botcmd::shown(*cmd_off, botcfg::actionsOn(p, r.kind), val, sizeof(val));
    else if (botcfg::quietOff(p)) textfit::copy(val, sizeof(val), TR("Off"));
    else snprintf(val, sizeof(val), "%02d:00", botcfg::hour(p, r.kind));
    lv_obj_t* v = rowPick(row, val, botcfg::isHour(r.kind) ? 60 : cmd_off ? 80 : 150, onBotRow, (void*)(uintptr_t)i);
    if (cmd_off) s_allowed_lbl = v;
  }
}

void UITask::botTab(int tab) {
  if (tab < 0 || tab >= botcfg::TAB_COUNT) return;
  botview::s_tab = (uint8_t)tab;
  buildBot();
}

void UITask::botToggle(int row, bool on) {
  if (!_prefs || row < 0 || row >= botcfg::rowCount(botview::s_tab)) return;
  uint8_t* fl = botcfg::flag(_prefs, botcfg::row(botview::s_tab, row).kind);
  if (!fl) return;
  *fl = on ? 1 : 0;
  prefsSave();
  botShowAllowed(_prefs);
}

void UITask::botGap(int idx) {
  if (!_prefs || idx < 0 || idx >= NodePrefs::BOT_GAP_COUNT) return;
  _prefs->bot_gap_idx = (uint8_t)idx;
  prefsSave();
}

// A command's switch in the Allowed popup: the mask is the row's the popup opened on.
void UITask::botCmd(int id, bool on) {
  using namespace botview;
  if (!_prefs || s_row < 0 || s_row >= botcfg::rowCount(s_tab)) return;
  uint16_t* off = botcfg::cmdOff(_prefs, botcfg::row(s_tab, s_row).kind);
  if (!off || id < 0 || id >= botcmd::COUNT) return;
  if (on) *off &= ~botcmd::flag(id);
  else    *off |= botcmd::flag(id);
  prefsSave();
  botShowAllowed(_prefs);
}

// Tap on a value row: its editor.
void UITask::botRow(int row) {
  using namespace botview;
  NodePrefs* p = _prefs;
  if (!p || row < 0 || row >= botcfg::rowCount(s_tab)) return;
  s_row = row;
  const botcfg::Row& r = botcfg::row(s_tab, row);
  int cap;
  if (char* t = botcfg::text(p, r.kind, cap)) {
    bool reply = !botcfg::isTrigger(r.kind);
    TextEntry te = { i18n::tr(r.label), onBotTextKb };
    te.text = t;
    te.max_bytes = cap - 1;
    te.words = reply;
    te.hint = botcfg::isTrigger(r.kind) ? TR("e.g. !hi, or * for any message") : TR("Reply text");
    lv_obj_t* panel = navTextEntry(te);
    if (reply) {
      lv_obj_t* chips = placeholderChips(panel, _nav_ta);   // the ones the bot fills in
      for (int i = 0; i < botcfg::REPLY_PLACEHOLDER_COUNT; i++) botChip(botcfg::REPLY_PLACEHOLDERS[i], chips);
      msgtext::sensorPlaceholders(&sensors, board.getMCUTemperature(), [](const char* ph, void* c) {
        if (!botcfg::replyPlaceholder(ph)) botChip(ph, c);   // else already there
      }, chips);
    }
    return;
  }

  if (uint16_t* off = botcfg::cmdOff(p, r.kind)) {
    lv_obj_t* g = group(scrollList(navPopupPanel(TR("Allowed commands"), true)), nullptr);
    for (int i = 0; i < botcmd::count(botcfg::actionsOn(p, r.kind)); i++)
      switchRow(g, botcmd::CMDS[i].label, i18n::tr(botcmd::CMDS[i].hint), !(*off & botcmd::flag(i)), onBotCmd, (void*)(uintptr_t)i);
    return;
  }

  if (r.kind == botcfg::CHANNEL || r.kind == botcfg::ROOM) {
    lv_obj_t* panel = navPopupPanel(r.kind == botcfg::CHANNEL ? TR("Answer on channel") : TR("Answer in room"), true);
    lv_obj_t* list = lv_obj_create(panel);
    styleSurface(list, theme::BG);
    lv_obj_set_width(list, LV_PCT(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, theme::GAP, 0);
    int n = 0;
    if (r.kind == botcfg::CHANNEL) {
      for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
        ChannelDetails ch;
        if (!the_mesh.getChannel(i, ch) || !ch.name[0]) continue;
        lv_obj_t* rw = listRow(list, ch.name, NULL, onBotPick, (void*)(uintptr_t)i);
        if (i == *p->botCh(botcfg::s_ch_slot).idx) styleSelected(rw, true);
        n++;
      }
    } else {
      int total = the_mesh.getNumContacts();
      for (int i = 0; i < total && n < (int)(sizeof(s_rooms) / sizeof(s_rooms[0])); i++) {
        ContactInfo c;
        if (!the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c) || c.type != ADV_TYPE_ROOM) continue;
        memcpy(s_rooms[n], c.id.pub_key, NodePrefs::FAVOURITE_PREFIX_LEN);
        lv_obj_t* rw = listRow(list, c.name, NULL, onBotPick, (void*)(uintptr_t)n);
        if (memcmp(c.id.pub_key, p->bot_room_prefix, NodePrefs::FAVOURITE_PREFIX_LEN) == 0)
          styleSelected(rw, true);
        n++;
      }
    }
    if (n == 0) label(list, r.kind == botcfg::CHANNEL ? TR("No channels.") : TR("No room servers in your contacts."),
                      THEME_FONT_SMALL, theme::TEXT_MUTED);
    return;
  }

  if (botcfg::isHour(r.kind)) {
    lv_obj_t* panel = navPopupPanel(i18n::tr(r.label), false);
    label(panel, TR("Same hour for both = no quiet hours."), THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_obj_t* rw = centerRow(panel);
    botHourButton(rw, LV_SYMBOL_MINUS, B_MINUS, false);
    s_hour_lbl = label(rw, "", THEME_FONT_LARGE, theme::TEXT);
    lv_obj_set_width(s_hour_lbl, 80);
    lv_obj_set_style_text_align(s_hour_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_fmt(s_hour_lbl, "%02d:00", botcfg::hour(p, r.kind));
    botHourButton(rw, LV_SYMBOL_PLUS, B_PLUS, false);
    rw = centerRow(panel);
    botHourButton(rw, i18n::Join(LV_SYMBOL_OK " ", TR("Done")), B_DONE, true);
  }
}

void UITask::botTextDone(bool ok) {
  using namespace botview;
  if (ok && _nav_ta && _prefs && s_row >= 0 && s_row < botcfg::rowCount(s_tab)) {
    int cap;
    char* t = botcfg::text(_prefs, botcfg::row(s_tab, s_row).kind, cap);
    if (t) {
      textfit::copy(t, cap, lv_textarea_get_text(_nav_ta));
      prefsSave();
    }
  }
  navClosePopup();
  if (ok) buildBot();
}

void UITask::botPick(int idx) {
  using namespace botview;
  if (!_prefs || s_row < 0) return;
  botcfg::Kind k = botcfg::row(s_tab, s_row).kind;
  if (k == botcfg::CHANNEL) *_prefs->botCh(botcfg::s_ch_slot).idx = (uint8_t)idx;
  else if (k == botcfg::ROOM && idx >= 0 && idx < (int)(sizeof(s_rooms) / sizeof(s_rooms[0]))) botcfg::setRoom(_prefs, s_rooms[idx]);
  prefsSave();
  navClosePopup();
  buildBot();
}

void UITask::botHour(uint8_t act) {
  using namespace botview;
  if (!_prefs || s_row < 0) return;
  botcfg::Kind k = botcfg::row(s_tab, s_row).kind;
  uint8_t& h = botcfg::hour(_prefs, k);
  if (act == B_DONE) {
    prefsSave();
    navClosePopup();
    buildBot();
    return;
  }
  h = (uint8_t)((h + (act == B_PLUS ? 1 : 23)) % 24);
  prefsSave();   // the popup may be closed without Done
  if (s_hour_lbl) lv_label_set_text_fmt(s_hour_lbl, "%02d:00", h);
}
