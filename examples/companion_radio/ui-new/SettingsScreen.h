#pragma once
// Custom screen — not part of upstream UITask.cpp
// Included by UITask.cpp.

#include "../TextFit.h"
#if defined(GDFU_PROXY) && defined(NRF52_PLATFORM)
#include <helpers/gdfu/GdfuProxy.h>   // Settings > System > GDFU proxy
#endif
#include "../Features.h"
#include "../RadioPresets.h"
#include "RadioParamsEditor.h"
#include "RadioPresetPicker.h"
#include "DateTimeEditor.h"
#include "AccordionList.h"
#include "PopupMenu.h"   // scope list management's per-row action menu
#include "InfoKit.h"     // value / switch rows
#include "../ui-core/Battery.h"   // the Battery curve row
#include "../ui-core/BattLearn.h"
#include "../GeoUtils.h"          // Position typed in

class SettingsScreen : public UIScreen {
  UITask* _task;

  enum SettingItem {
    // Display section
    SECTION_DISPLAY,
    SCHEMA_DISPLAY,   // the schema's display and time settings (ui-core/SettingsSchema.h)
#if FEAT_DISPLAY_ROTATION_SETTING
    ROTATION,
#endif
#if FEAT_JOYSTICK_ROTATION_SETTING
    JOY_ROTATION,
#endif
#if FEAT_FULL_REFRESH_SETTING
    EINK_FULL_REFRESH,
    EINK_PANEL_SLEEP,
#endif
    // Sound section
    SECTION_SOUND,
    BUZZER,
    SCHEMA_SOUND,     // volume, quiet hours, what plays for what
    // Home pages section
    SECTION_HOME_PAGES,
    HOME_CLOCK, HOME_FAVOURITES, HOME_STATUS, HOME_BT, HOME_ADVERT,
    HOME_SETTINGS, HOME_QUICK_MSG,
    HOME_TOOLS, HOME_SHUTDOWN, HOME_MAP,
    // Radio section
    SECTION_RADIO,
    TX_POWER,
    RADIO_PRESET,
    CUSTOM_FREQ, CUSTOM_SF, CUSTOM_BW, CUSTOM_CR,
#if FEAT_RX_POWERSAVE
    POWER_SAVE,
#endif
    TX_APC,
    SCOPE_NAME,
    SCHEMA_RADIO,     // the advanced radio options
    // System section
    SECTION_SYSTEM,
    DEVICE_NAME,
    SCHEMA_SYSTEM,    // power, units
    BATT_CURVE,
    REBOOT,
#if defined(GDFU_PROXY) && defined(NRF52_PLATFORM)
    GDFU_PROXY_MODE,  // restart as a GDFU proxy (helpers/gdfu)
#endif
    FACTORY_RESET,
    // Keyboard section
    SECTION_KEYBOARD,
    KEYBOARD_TYPE,
    KEYBOARD_MAIN_ALPHABET,
    KEYBOARD_ALPHABET,
#if defined(CARDKB_I2C)   // the CardKB only: a built-in keyboard is always Compact (KB_BUILTIN_KEYBOARD)
    KEYBOARD_CARDKB_COMPACT,
#endif
#if UI_EXT_KEYBOARD       // Latin keycaps: the CardKB, the Cardputer
    KEYBOARD_CYRILLIC,
#endif
#if UI_EXT_KEYBOARD       // a language's letters: with Alt, or the CardKB's Fn
    KEYBOARD_ALT_LETTERS,
#endif
    // Contacts section
    SECTION_CONTACTS, DM_FILTER, CH_FILTER, ROOM_FILTER, SCHEMA_CONTACTS, PRUNE_NOW, SCHEMA_AUTO_ADD,
    // Privacy section: what adverts carry, who may ask for telemetry, the pairing PIN
    SECTION_PRIVACY, SCHEMA_PRIVACY, OWN_POSITION, SCHEMA_TELEMETRY,
#ifdef BLE_PIN_CODE
    BLE_PIN,
#endif
    // Messages section
    SECTION_MESSAGES,
    SCHEMA_MESSAGES,
#ifdef HIST_FLASH
    DELETE_HISTORY,
#endif
    MSG_SLOT_0, MSG_SLOT_1, MSG_SLOT_2, MSG_SLOT_3, MSG_SLOT_4,
    MSG_SLOT_5, MSG_SLOT_6, MSG_SLOT_7, MSG_SLOT_8, MSG_SLOT_9,
    Count,
    // Not walked from the enum: placed right after the schema's "Lock screen" row.
    LOCK_PIN,
    // ...and right before its "Time zone" row.
    SET_CLOCK
#if FEAT_KID_MODE
    , KID_CHANNEL,
    KID_MODE
#endif
  };
  // A schema setting's row: SCHEMA_ITEM + its index in settings::ALL.
  static const int SCHEMA_ITEM = 128;
#if FEAT_KID_MODE
  static_assert((int)KID_MODE < SCHEMA_ITEM, "SettingsScreen item enum overlaps SCHEMA_ITEM");
#endif

  // Cursor + scroll, fold state and the flattened visible list are owned by the
  // shared AccordionList helper. We keep only the section→SettingItem mapping it
  // needs (sections are walked once from the enum, honouring the #if guards).
  int  _selected = 0;   // SettingItem under the cursor, resolved per input/render
  int  _reserve = 0;    // right-edge px reserved for the scrollbar (0 when list fits)
  bool _dirty = false;
  bool _keep_place = false;   // set when opening a screen from a row, so Back lands on it

  AccordionList _acc;
  static const int NUM_SECTIONS = 9;
  // Every SettingItem in list order, section after section: each enum row and
  // each schema setting is there at most once, so no section can run out.
  uint8_t _items[(int)Count + settings::COUNT];
  uint8_t _sec_start[NUM_SECTIONS];              // the section's first row in _items
  uint8_t _sec_count[NUM_SECTIONS];
  uint8_t _sec_header[NUM_SECTIONS];             // the SECTION_* enum for each section
  int     _num_sections = 0;

#if FEAT_FULL_REFRESH_SETTING
  static const char* EINK_FULL_REFRESH_LABELS[5];
  static const int   EINK_FULL_REFRESH_COUNT = 5;
#endif

  // The companion's own radio fields, as the shared preset picker's target
  // (Tools › Repeater points the same picker at the dedicated repeater profile).
  RadioPresetPicker::Target radioTarget(NodePrefs* p) const {
    return { &p->freq, &p->bw, &p->sf, &p->cr };
  }

  // Value column start, pulled left by the scrollbar gutter so right-side
  // values never render under the indicator when the list scrolls.
  int valCol(DisplayDriver& display) const { return display.valCol() - _reserve; }

  // Shared 0/90/180/270 labels for display + joystick rotation.
  static const char* rotLabel(uint8_t r) {
    static const char* const L[] = { TRN("0 deg"), TRN("90 deg"), TRN("180 deg"), TRN("270 deg") };
    return i18n::tr(L[r & 3]);
  }

  // Level boxes ending at the row's right edge, like every other value.
  void renderBar(DisplayDriver& display, int x, int y, int value, int max_val) {
    const int gap     = 2;
    const int right   = display.width() - _reserve - 2;
    const int avail   = right - x;
    const int raw     = (avail - (max_val - 1) * gap) / max_val;
    const int cap     = display.getLineHeight() - 2;
    const int box_h   = raw < cap ? (raw < 2 ? 2 : raw) : cap;
    const int box_w   = box_h;
    x = right - (max_val * box_w + (max_val - 1) * gap);
    for (int i = 0; i < max_val; i++) {
      int bx = x + i * (box_w + gap);
      display.drawRect(bx, y, box_w, box_h);
      if (i < value)
        display.fillRect(bx + 1, y + 1, box_w - 2, box_h - 2);
    }
  }



  bool isSection(int item) const {
    return item == SECTION_DISPLAY || item == SECTION_SOUND ||
           item == SECTION_HOME_PAGES ||
           item == SECTION_RADIO   || item == SECTION_SYSTEM ||
           item == SECTION_KEYBOARD ||
           item == SECTION_CONTACTS || item == SECTION_MESSAGES ||
           item == SECTION_PRIVACY;
  }

  const char* sectionName(int item) const {
    if (item == SECTION_DISPLAY)    return TR("Display");
    if (item == SECTION_SOUND)      return TR("Sound");
    if (item == SECTION_HOME_PAGES) return TR("Home pages");
    if (item == SECTION_RADIO)      return TR("Radio");
    if (item == SECTION_SYSTEM)     return TR("System");
    if (item == SECTION_KEYBOARD)   return TR("Keyboard");
    if (item == SECTION_CONTACTS)   return TR("Contacts");
    if (item == SECTION_MESSAGES)   return TR("Messages");
    if (item == SECTION_PRIVACY)    return TR("Privacy");
    return "";
  }

  // Walk the SettingItem enum once, bucketing items under their section header.
  // #if-guarded items need no special handling — they simply aren't in the enum.
  // A SCHEMA_* placeholder becomes the schema's settings of its sections, in
  // the schema's order -- so a setting added there shows here too.
  void buildSections() {
    int cur = -1, n = 0;
    auto put = [&](int item) { _items[n++] = (uint8_t)item; _sec_count[cur]++; };
    for (int i = 0; i < (int)Count; i++) {
      if (isSection(i)) {
        if (++cur >= NUM_SECTIONS) break;
        _sec_header[cur] = (uint8_t)i;
        _sec_start[cur]  = (uint8_t)n;
        _sec_count[cur]  = 0;
      } else if (cur >= 0 && isSchemaGroup(i)) {
        for (int k = 0; k < settings::COUNT; k++)
          if (schemaIn(i, settings::ALL[k].section) && settings::shown(settings::ALL[k])) {
            if (settings::ALL[k].offset == offsetof(NodePrefsFields, tz_offset_min)) put(SET_CLOCK);
            put(SCHEMA_ITEM + k);
            if (settings::ALL[k].offset == offsetof(NodePrefsFields, auto_lock)) {
              put(LOCK_PIN);
#if FEAT_KID_MODE
              put(KID_CHANNEL);
              put(KID_MODE);
#endif
            }
          }
      } else if (cur >= 0) {
        put(i);
      }
    }
    _num_sections = cur + 1;
  }

  static bool isSchemaGroup(int item) {
    return item == SCHEMA_DISPLAY || item == SCHEMA_SOUND || item == SCHEMA_SYSTEM ||
           item == SCHEMA_CONTACTS || item == SCHEMA_MESSAGES || item == SCHEMA_RADIO || item == SCHEMA_AUTO_ADD ||
           item == SCHEMA_PRIVACY || item == SCHEMA_TELEMETRY;
  }
  // Which schema sections a placeholder stands for.
  static bool schemaIn(int group, uint8_t sec) {
    using namespace settings;
    switch (group) {
      case SCHEMA_DISPLAY:  return sec == SEC_DISPLAY || sec == SEC_TIME;
      case SCHEMA_SOUND:    return sec == SEC_SOUND || sec == SEC_QUIET || sec == SEC_SOUND_FOR;
      case SCHEMA_SYSTEM:   return sec == SEC_POWER || sec == SEC_UNITS;
      case SCHEMA_CONTACTS: return sec == SEC_CONTACTS;
      case SCHEMA_AUTO_ADD: return sec == SEC_AUTO_ADD;
      case SCHEMA_RADIO:    return sec == SEC_RADIO_ADV;
      case SCHEMA_PRIVACY:  return sec == SEC_PRIVACY;
      case SCHEMA_TELEMETRY: return sec == SEC_TELEMETRY;
      case SCHEMA_MESSAGES: return sec == SEC_MESSAGES;
    }
    return false;
  }
  // The number pad for the lock PIN, with what it's asking for.
  void beginPinEntry(const char* prompt) {
#if FEAT_KID_MODE
    kidmode::scrub(_kb->buf, sizeof(_kb->buf));
#endif
    _kb->beginPin("", KeyboardWidget::PIN_MAX_LEN, false, prompt);
    _kb->clearPlaceholders();   // a PIN is literal, not a template message
  }

  // Brightness and volume: a row of level boxes, stopping at both ends.
  static bool isBar(const settings::Setting& st) {
    return st.offset == offsetof(NodePrefsFields, display_brightness) || st.offset == offsetof(NodePrefsFields, buzzer_volume);
  }

  // A schema setting: its short label, the value flush right (a switch for
  // on / off, brightness and volume as bars); a value too long for the room
  // beside the label is cut, and scrolls while selected.
  int renderSchema(DisplayDriver& display, const settings::Setting& st, NodePrefs* p, int y, bool sel) {
    const char* label = settings::shortLabel(st);
    if (!p) { display.setCursor(2, y); display.print(label); return 0; }
    if (isBar(st)) {
      display.setCursor(2, y);
      display.print(label);
      renderBar(display, valCol(display), y, settings::get(*p, st) + 1, settings::choices(*p, st));
      return 0;
    }
    if (!st.option) {   // a switch
      return info::switchRow(display, y, label, settings::get(*p, st) != 0, sel, _reserve);
    }
    char v[24];
    settings::text(*p, st, v, sizeof(v));
    return info::valueRow(display, y, label, v, sel, _reserve);
  }

  // (Re)load the section sizes into the accordion (folds all, resets the cursor).
  void resetList() {
    uint8_t sizes[NUM_SECTIONS];
    for (int i = 0; i < _num_sections; i++) sizes[i] = _sec_count[i];
    _acc.begin(sizes, _num_sections);
  }

  // Resolve the accordion's selected row to a SettingItem (header → SECTION_*).
  int currentItem() const {
    const AccordionList::Row& r = _acc.selected();
    return (r.item < 0) ? _sec_header[r.sec] : _items[_sec_start[r.sec] + r.item];
  }

  bool isHomePage(int item) const {
    return item == HOME_CLOCK    || item == HOME_STATUS     || item == HOME_BT      ||
           item == HOME_ADVERT   || item == HOME_TOOLS      ||
           item == HOME_SHUTDOWN || item == HOME_SETTINGS   || item == HOME_QUICK_MSG ||
           item == HOME_FAVOURITES || item == HOME_MAP;
  }

  uint16_t homePageBit(int item) const {
    int bit = homePageBitIndex(item);
    // SETTINGS and QUICK_MSG are always visible (no mask bit). All other pages
    // — including FAVOURITES — toggle via home_pages_mask.
    if (bit < 0 || bit == NodePrefs::HPB_SETTINGS || bit == NodePrefs::HPB_QUICK_MSG) return 0;
    // Status took over the Radio, GPS and Sensors pages: it owns all three bits.
    if (item == HOME_STATUS) return NodePrefs::HP_RADIO | NodePrefs::HP_GPS | NodePrefs::HP_SENSORS;
    return (uint16_t)(1 << bit);
  }

  const char* homePageLabel(int item) const {
    int bit = homePageBitIndex(item);
    return NodePrefs::homePageLabel((uint8_t)(bit >= 0 ? bit : NodePrefs::HPB_COUNT));
  }

  bool homePageVisible(int item, const NodePrefs* p) const {
    if (item == HOME_SETTINGS || item == HOME_QUICK_MSG) return true;
    uint16_t bit = homePageBit(item);
    if (!bit) return false;
    uint16_t mask = (p && p->home_pages_mask) ? p->home_pages_mask : NodePrefs::HP_ALL;
    return (mask & bit) != 0;
  }

  bool homePageToggleable(int item) const {
    return item != HOME_SETTINGS && item != HOME_QUICK_MSG;
  }

  // Returns the bit-index used in page_order for this SettingItem, or -1.
  // Bit-index values are defined once in NodePrefs::HomePageBit.
  int homePageBitIndex(int item) const {
    if (item == HOME_CLOCK)     return NodePrefs::HPB_CLOCK;
    if (item == HOME_FAVOURITES) return NodePrefs::HPB_FAVOURITES;
    if (item == HOME_STATUS)    return NodePrefs::HPB_RADIO;   // the old Radio slot
    if (item == HOME_BT)        return NodePrefs::HPB_BLUETOOTH;
    if (item == HOME_ADVERT)    return NodePrefs::HPB_ADVERT;
    if (item == HOME_TOOLS)     return NodePrefs::HPB_TOOLS;
    if (item == HOME_SHUTDOWN)  return NodePrefs::HPB_SHUTDOWN;
    if (item == HOME_MAP)       return NodePrefs::HPB_MAP;
    if (item == HOME_SETTINGS)  return NodePrefs::HPB_SETTINGS;
    if (item == HOME_QUICK_MSG) return NodePrefs::HPB_QUICK_MSG;
    return -1;
  }

  // The rows HOME_CLOCK..HOME_MAP list the pages in the order Home shows them
  // (page_order), so a page's number is its row. page_order also keeps slots
  // for retired pages (Recent; GPS and Sensors, now in Status) that have no
  // row: they are skipped when numbering and when moving a page.
  static const int HOME_ROWS = HOME_MAP - HOME_CLOCK + 1;

  int homeItemForBit(int bit) const {
    for (int it = HOME_CLOCK; it <= HOME_MAP; it++)
      if (homePageBitIndex(it) == bit) return it;
    return -1;
  }

  // The page item shown on home row `row`.
  int homePageAtRow(int row, const NodePrefs* p) const {
    int order[HOME_ROWS];
    int n = 0;
    if (p && p->page_order_set == NodePrefs::PAGE_ORDER_MAGIC) {
      for (int i = 0; i < NodePrefs::PAGE_ORDER_LEN && n < HOME_ROWS; i++) {
        uint8_t v = p->page_order[i];
        if (v < 1 || v > NodePrefs::HPB_COUNT) break;
        int it = homeItemForBit(v - 1);
        if (it >= 0) order[n++] = it;
      }
    }
    for (int it = HOME_CLOCK; it <= HOME_MAP && n < HOME_ROWS; it++) {   // any page the order lacks
      bool have = false;
      for (int k = 0; k < n; k++) if (order[k] == it) { have = true; break; }
      if (!have) order[n++] = it;
    }
    return order[row - HOME_CLOCK];
  }

  // Makes page_order complete: the default sequence when there is none (or a
  // saved one lacks CLOCK: corrupted), else any page the saved one lacks (added
  // by a later firmware) at its end. Every bit keeps a slot (PAGE_ORDER_LEN ==
  // HPB_COUNT), retired ones too: RECENT shows nowhere, and Status stands in the
  // RADIO slot for the old Radio, GPS and Sensors pages.
  void ensurePageOrderInit(NodePrefs* p) const {
    if (!p) return;
    static const uint8_t DEFAULT_ORDER[] = {
      NodePrefs::HPB_CLOCK, NodePrefs::HPB_FAVOURITES,
      NodePrefs::HPB_RECENT, NodePrefs::HPB_RADIO,
      NodePrefs::HPB_BLUETOOTH, NodePrefs::HPB_ADVERT,
#if ENV_INCLUDE_GPS == 1
      NodePrefs::HPB_GPS,
#endif
#if UI_SENSORS_PAGE == 1
      NodePrefs::HPB_SENSORS,
#endif
      NodePrefs::HPB_SETTINGS, NodePrefs::HPB_MAP, NodePrefs::HPB_TOOLS,
      NodePrefs::HPB_QUICK_MSG, NodePrefs::HPB_SHUTDOWN,
    };
    uint16_t present = 0;
    int len = 0;
    if (p->page_order_set == NodePrefs::PAGE_ORDER_MAGIC) {
      for (; len < NodePrefs::PAGE_ORDER_LEN; len++) {
        uint8_t v = p->page_order[len];
        if (v < 1 || v > NodePrefs::HPB_COUNT) break;
        present |= (uint16_t)(1u << (v - 1));
      }
    }
    if (!(present & (1u << NodePrefs::HPB_CLOCK))) {
      memset(p->page_order, 0, sizeof(p->page_order));
      present = 0;
      len = 0;
    }
    for (uint8_t bit : DEFAULT_ORDER)
      if (!(present & (1u << bit)) && len < NodePrefs::PAGE_ORDER_LEN) p->page_order[len++] = bit + 1;
    p->page_order_set = NodePrefs::PAGE_ORDER_MAGIC;
  }

  // Swaps item's page_order slot with the nearest page that has a row in the
  // given direction (-1=earlier, +1=later); false when it is already at the end.
  bool movePageInOrder(int item, int delta, NodePrefs* p) {
    ensurePageOrderInit(p);
    int bit = homePageBitIndex(item);
    if (bit < 0) return false;
    int cur = -1, total = 0;
    for (int i = 0; i < NodePrefs::PAGE_ORDER_LEN; i++) {
      uint8_t v = p->page_order[i];
      if (v < 1 || v > NodePrefs::HPB_COUNT) break;
      if ((int)(v - 1) == bit) cur = i;
      total++;
    }
    if (cur < 0) return false;
    int next = cur + delta;
    while (next >= 0 && next < total && homeItemForBit(p->page_order[next] - 1) < 0) next += delta;
    if (next < 0 || next >= total) return false;
    uint8_t tmp = p->page_order[cur];
    p->page_order[cur] = p->page_order[next];
    p->page_order[next] = tmp;
    return true;
  }

  bool isMsgSlot(int item) const {
    return item >= MSG_SLOT_0 && item <= MSG_SLOT_9;
  }

  int msgSlotIndex(int item) const {
    return item - MSG_SLOT_0;
  }

  // Returns 0, or the ms until the selected row's value should next redraw
  // to keep a marquee animation going (see DisplayDriver::drawTextEllipsized).
  int renderItem(DisplayDriver& display, int item, int y, bool sel) {
    NodePrefs* p = _task->getNodePrefs();
    int mq = 0;
    char buf[24];
    auto val = [&](const char* label, const char* v) { mq = info::valueRow(display, y, label, v, sel, _reserve); };
    auto sw  = [&](const char* label, bool on) { mq = info::switchRow(display, y, label, on, sel, _reserve); };

    drawRowSelection(display, y, sel, _reserve);
    display.setCursor(2, y);

    if (item >= SCHEMA_ITEM) {
      mq = renderSchema(display, settings::ALL[item - SCHEMA_ITEM], p, y, sel);
    } else if (item == BUZZER) {
#ifdef PIN_BUZZER
      static const char* labels[] = { TRN("On"), TRN("Off"), TRN("Auto") };
      int m = _task->getBuzzerMode();
      val(TR("Sound"), i18n::tr(labels[m < 3 ? m : 0]));
#else
      val(TR("Sound"), "N/A");
#endif
    } else if (isHomePage(item)) {
      if (p) ensurePageOrderInit(p);
      const int page = homePageAtRow(item, p);
      char label[24];
      snprintf(label, sizeof(label), "%2d %s", item - HOME_CLOCK + 1, homePageLabel(page));
      if (!homePageToggleable(page)) val(label, TR("always"));
      else                           sw(label, homePageVisible(page, p));
    } else if (item == TX_POWER) {
      snprintf(buf, sizeof(buf), "%d dBm", p ? p->tx_power_dbm : 0);
      val(TR("TX Pwr"), buf);
    } else if (item == RADIO_PRESET) {
      val(TR("Preset"), p ? _picker.currentName(p, radioTarget(p)) : TR("Custom"));
    } else if (item == CUSTOM_FREQ) {
      if (sel && _editor.active()) {   // the digit editor where the value stands
        display.print(TR("Freq"));
        _editor.render(display, display.width() - _reserve - 2 - display.getTextWidth("000.000"), y);
      } else {
        snprintf(buf, sizeof(buf), "%.3f", p ? p->freq : 0.0f);
        val(TR("Freq"), buf);
      }
    } else if (item == CUSTOM_SF) {
      snprintf(buf, sizeof(buf), "%d", p ? (int)p->sf : 0);
      val(TR("SF"), buf);
    } else if (item == CUSTOM_BW) {
      snprintf(buf, sizeof(buf), "%.1f kHz", p ? p->bw : 0.0f);
      val(TR("BW"), buf);
    } else if (item == CUSTOM_CR) {
      snprintf(buf, sizeof(buf), "%d", p ? (int)p->cr : 0);
      val(TR("CR"), buf);
#if FEAT_RX_POWERSAVE
    } else if (item == POWER_SAVE) {
      // Forced off (and locked) while the repeater is on — it must hear all traffic.
      // Off / On (catches every node) / Max (sleeps longer: v1.16+ nodes only).
      static const char* const PS_NAMES[] = { TRN("Off"), TRN("On"), TRN("Max") };
      if (p && p->client_repeat) val(TR("Pwr save"), "--");
      else val(TR("Pwr save"), i18n::tr(PS_NAMES[p && p->rx_powersave <= 2 ? p->rx_powersave : 0]));
#endif
    } else if (item == TX_APC) {
      // Suppressed (and locked) while repeating — a repeater holds full TX power.
      if (p && p->client_repeat) val(TR("Auto pwr"), "--");
      else sw(TR("Auto pwr"), p && p->tx_apc);
    } else if (item == SCOPE_NAME) {
      const ScopeList& sl = the_mesh.scopeList();
      val(TR("Scope"), sl.name(sl.default_idx));
    } else if (item == LOCK_PIN) {
      sw(TR("Screen PIN"), _task->passwordLockEnabled());
#if FEAT_KID_MODE
    } else if (item == KID_CHANNEL) {
      ChannelDetails ch;
      val(TR("Kid channel"), the_mesh.kidAllowedChannel(&ch) != NodePrefs::NO_CHANNEL ? ch.name : TR("None"));
    } else if (item == KID_MODE) {
      sw(TR("Kid mode"), _task->kidModeActive());
#endif
    } else if (item == SET_CLOCK) {
      struct tm t;
      if (sel && _clock_ed.active) _clock_ed.render(display, 2, y);   // the whole row: 16 characters
      else if (_task->core().localNow(t)) {
        snprintf(buf, sizeof(buf), "%02d-%02d %02d:%02d", t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
        val(TR("Clock"), buf);
        if (mq <= 0 || mq > 10000) mq = 10000;   // the minute moves on
      } else val(TR("Clock"), TR("Not set"));
    } else if (item == DEVICE_NAME) {
      val(TR("Name"), the_mesh.getNodeName());
    } else if (item == BATT_CURVE) {
      static const char* SRC[] = { TRN("Built in"), TRN("Manual"), TRN("Learned") };
      val(TR("Batt curve"), i18n::tr(p ? SRC[battlearn::source(p->batt_curve_mv, p->batt_curve_src)] : SRC[0]));
    } else if (item == REBOOT) {
      display.print(TR("Restart"));   // action row: Enter reboots this device
#if defined(GDFU_PROXY) && defined(NRF52_PLATFORM)
    } else if (item == GDFU_PROXY_MODE) {
      display.print(TR("GDFU proxy"));   // action row: Enter restarts as a radio update proxy
#endif
    } else if (item == FACTORY_RESET) {
      display.print(TR("Factory reset"));   // action row: asks twice, then erases everything
    } else if (item == OWN_POSITION) {
      int32_t lat, lon;
      if (_task->core().gpsEnabled()) val(TR("Position"), TR("GPS"));
      else if (_task->core().fixedPosition(lat, lon)) {
        snprintf(buf, sizeof(buf), "%.4f,%.4f", lat / 1e6, lon / 1e6);
        val(TR("Position"), buf);
      } else val(TR("Position"), TR("None"));
#ifdef BLE_PIN_CODE
    } else if (item == BLE_PIN) {
#if FEAT_KID_MODE
      if (_task->kidModeActive()) {
        val(TR("BT PIN"), TR("Locked"));
      } else
#endif
      {
        if (p && p->ble_pin) snprintf(buf, sizeof(buf), "%06lu", (unsigned long)p->ble_pin);
        val(TR("BT PIN"), p && p->ble_pin ? buf : TR("Random"));
      }
#endif
    } else if (item == KEYBOARD_TYPE) {
      val(TR("Type"), (p && p->keyboard_type) ? "T9" : TR("ABC"));
    } else if (item == KEYBOARD_MAIN_ALPHABET) {
      val(TR("Main"), NodePrefs::keyboardAlphabetLabel(p ? p->keyboard_main_alphabet : 0));
    } else if (item == KEYBOARD_ALPHABET) {
      val(TR("Additional"), NodePrefs::keyboardAlphabetLabel(p ? p->keyboard_alt_alphabet : 0));
#if defined(CARDKB_I2C)   // the CardKB only: a built-in keyboard is always Compact (KB_BUILTIN_KEYBOARD)
    } else if (item == KEYBOARD_CARDKB_COMPACT) {
      val(TR("Ext. KB"), (p && p->keyboard_cardkb_compact) ? TR("Compact") : TR("Full"));
#endif
#if UI_EXT_KEYBOARD
    } else if (item == KEYBOARD_CYRILLIC) {
      char layout[24] = "";
      if (p) settings::optCyrillicKeys(p->keyboard_cyrillic, layout, sizeof(layout), *p);
      val(TR("Cyrillic"), layout);
#endif
#if UI_EXT_KEYBOARD
    } else if (item == KEYBOARD_ALT_LETTERS) {
      char alt[24] = "";
      if (p) settings::optAltLetters(p->keyboard_alt_letters, alt, sizeof(alt), *p);
      val(KB_HAS_ALT_KEY ? TR("Alt letters") : TR("Fn letters"), alt);
#endif
#if FEAT_DISPLAY_ROTATION_SETTING
    } else if (item == ROTATION) {
      val(TR("Rotation"), rotLabel(p ? p->display_rotation - DISPLAY_ROTATION : 0));
#endif
#if FEAT_JOYSTICK_ROTATION_SETTING
    } else if (item == JOY_ROTATION) {
      val(TR("Joystick"), rotLabel(p ? p->joystick_rotation : 0));
#endif
#if FEAT_FULL_REFRESH_SETTING
    } else if (item == EINK_FULL_REFRESH) {
      uint8_t idx = p ? p->eink_full_refresh_every : 0;
      if (idx >= EINK_FULL_REFRESH_COUNT) idx = 0;
      val(TR("Full rfsh"), i18n::tr(EINK_FULL_REFRESH_LABELS[idx]));
    } else if (item == EINK_PANEL_SLEEP) {
      val(TR("Panel sleep"), (p && p->eink_panel_sleep) ? TR("On") : TR("Off"));
#endif
    } else if (item == DM_FILTER) {
      val(TR("Direct"), (p && p->dm_show_all) ? TR("All") : TR("Fav"));
    } else if (item == CH_FILTER) {
      val(TR("Channels"), (p && p->ch_fav_only) ? TR("Fav") : TR("All"));
    } else if (item == ROOM_FILTER) {
      val(TR("Rooms"), (p && p->room_fav_only) ? TR("Fav") : TR("All"));
    } else if (item == PRUNE_NOW) {
      display.print(TR("Remove inactive"));   // action row: Enter counts + confirms + removes
#ifdef HIST_FLASH
    } else if (item == DELETE_HISTORY) {
      display.print(TR("Delete history"));   // action row: Enter confirms + erases
#endif
    } else if (isMsgSlot(item)) {
      // A message template reads from the left, cut at the edge (scrolls when selected).
      int slot = msgSlotIndex(item);
      char label[5];
      snprintf(label, sizeof(label), "Q%d:", slot + 1);
      display.print(label);
      const char* tmpl = (p && p->custom_msgs[slot][0]) ? p->custom_msgs[slot] : TR("(empty)");
      int xm = 8 + display.getCharWidth() * 4;
      int r = display.drawTextEllipsized(xm, y, display.width() - xm - _reserve - 2, tmpl, sel);
      if (sel && r > 0) mq = r;
    }
    return mq;
  }

  // Keyboard state for editing message slots
  int            _edit_slot = -1;  // -1 = not editing, 0..9 = slot being edited
  bool           _edit_name = false;  // editing DEVICE_NAME via the keyboard
  bool           _edit_lock_pass = false; // setting the screen PIN via the keyboard
  char           _lock_pass_first[KeyboardWidget::PIN_MAX_LEN + 1] = "";   // the first entry, awaiting its repeat
  KeyboardWidget* _kb;

  // Scope list management (SCOPE_NAME row -> a full-screen add/rename/
  // delete/set-default list over the shared named-scope list, ScopeList.h).
  // Row 0 is always "*", rows 1..count are named entries, the trailing row
  // is a synthetic "+ Add scope" -- same shape as MessagesScreen's channel
  // picker. _scope_action_menu is the per-row Set default/Rename/Delete
  // popup (Enter on a row); the keyboard (_kb) is reused for both Add and
  // Rename's name entry, told apart by _scope_rename_idx (-1 = adding new).
  bool     _scope_mgmt_active = false;
  int      _scope_mgmt_sel = 0, _scope_mgmt_scroll = 0;
  PopupMenu _scope_action_menu;
  int      _scope_action_idx = -1;   // list index the open action menu targets
  // -2 = _kb not open for a scope name; -1 = _kb is adding a new scope;
  // >=0 = _kb is renaming that list index.
  int      _scope_rename_idx = -2;
  bool     _scope_delete_confirm_active = false;

  // Contacts > "Remove inactive" confirm -- a separate PopupMenu from
  // _scope_action_menu since this one pops up directly over the flat
  // Settings list (PRUNE_NOW's own row), not nested inside a sub-screen.
  PopupMenu _prune_confirm;
  char      _prune_confirm_title[40];

  // Display > Clock: the date and time edited in place, and the ask when
  // that puts the clock more than a few minutes back (UiCore::CLOCK_ASK_BACK).
  DateTimeEditor _clock_ed;
  PopupMenu _clock_confirm;
  char      _clock_confirm_title[40];
  uint32_t  _clock_pending = 0;
  void setClockNow(uint32_t utc, uint32_t back) {
    _task->core().setClock(utc);
    if (back > UiCore::CLOCK_ASK_BACK) {
      char m[40];
      UiCore::clockBackCost(m, sizeof(m), back);
      _task->showAlert(m, 2500);
    } else _task->showAlert(TR("Clock set"), 1000);
  }

  // Privacy > Position: Type in / From waypoint / Clear, then the waypoints;
  // the keyboard for typing one in. Privacy > BT PIN: the number pad.
  PopupMenu _pos_menu;
  bool      _pos_pick_wp = false;   // _pos_menu lists the waypoints
  bool      _edit_pos = false;
  bool      _edit_ble_pin = false;
  // System > Factory reset: asked twice (1, 2), 0 = not asking.
  PopupMenu _reset_confirm;
  uint8_t   _reset_stage = 0;

  int renderScopeMgmt(DisplayDriver& display) {
    display.setColor(UIColor::primary_txt);
    drawScreenHeader(display, TR("Scope"), -1, 0, true, _scope_action_menu.active);
    const ScopeList& sl = the_mesh.scopeList();
    int total = sl.totalCount() + 1;   // +1 synthetic "+ Add scope" row
    drawList(display, total, _scope_mgmt_sel, _scope_mgmt_scroll, [&](int idx, int y, bool sel, int reserve) {
      drawRowSelection(display, y, sel, reserve);
      display.setCursor(2, y);
      if (idx == sl.totalCount()) {
        display.print(TR("+ Add scope"));
      } else {
        display.print(sl.name((uint8_t)idx));
        if ((uint8_t)idx == sl.default_idx)
          display.drawTextRightAlign(display.width() - reserve - 2, y, TR("default"));
      }
      display.setColor(UIColor::primary_txt);
    });
    if (_scope_action_menu.active) _scope_action_menu.render(display);
    return _scope_action_menu.active ? 50 : 500;
  }

  // Radio preset picker — names are too long for the value column, so Enter on
  // RADIO_PRESET opens it as a full-width scrollable list instead of cycling.
  // Shared with Tools › Repeater (see RadioPresetPicker.h). _picker.saving means
  // _kb is open to name a new preset, not a message slot.
  RadioPresetPicker _picker;

  // Manual radio-parameter editing (digit-by-digit Freq editor + SF/BW/CR
  // stepping), shared with Tools › Repeater — see RadioParamsEditor.h.
  RadioParamsEditor _editor;

public:
  SettingsScreen(UITask* task, KeyboardWidget* kb)
    : _task(task), _kb(kb) {
    buildSections();
    resetList();
  }


#if FEAT_KID_MODE
  // Cancel and scrub an in-progress Screen PIN setup on sleep, lock, or Hall cover close.
  void cancelPinSetup() {
    kidmode::scrub(_lock_pass_first, sizeof(_lock_pass_first));
    if (!_edit_lock_pass) return;
    _edit_lock_pass = false;
    if (_kb) _kb->pin_mode = false;
    _task->clearPinBuf();
  }

  // Discard any open sub-editors/popups and unsaved edits when Kid Mode activates.
  void cancelSubmodes() {
    _dirty = false;
    _keep_place = false;
    onShow();
  }
#endif
#if FEAT_KID_MODE && defined(SOLO_TEST_HOOKS)
  bool pinFirstClean() const {
    for (char c : _lock_pass_first) if (c != '\0') return false;
    return true;
  }
#endif

  void onShow() override {
    const bool keep = _keep_place;   // back from a screen opened here: same row
    _keep_place = false;
    _task->savePrefsIfDirty(_dirty);   // a change made before a screen opened from here
    _edit_name = false;
    _edit_slot = -1;
    _picker.saving = false; _picker.menu.active = false; _picker.cancel();
    _scope_mgmt_active = false;
    _scope_rename_idx = -2;
    _scope_action_menu.active = false;
    _scope_delete_confirm_active = false;
    _prune_confirm.active = false;
    _pos_menu.active = false;
    _reset_confirm.active = false;
    _reset_stage = 0;
    _edit_pos = _edit_ble_pin = false;
#if FEAT_KID_MODE
    cancelPinSetup();
#else
    _lock_pass_first[0] = '\0';
    _edit_lock_pass = false;
#endif
    buildSections();   // rows that come and go (Language, with a pack put on or taken off)
    if (!keep) resetList();
    _editor.freq.active = false;
    _clock_ed.active = false;
    _clock_confirm.active = false;
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);

    if (_edit_slot >= 0 || _edit_name || _edit_lock_pass || _edit_pos || _edit_ble_pin || _scope_rename_idx != -2 || _picker.saving) {
      return _kb->render(display);
    }

    if (_scope_mgmt_active) return renderScopeMgmt(display);

    drawScreenHeader(display, TR("Settings"));

    int mq_delay = 0;
    _acc.render(display,
      // Section header: disclosure mark + name
      [&](int sec, int y, bool sel, int reserve, bool collapsed) {
        _reserve = reserve;
        display.setColor(UIColor::primary_txt);
        drawRowSelection(display, y, sel, reserve);
        drawDisclosure(display, 2, y, !collapsed);
        display.setCursor(2 + 2 * display.getCharWidth(), y);
        display.print(sectionName(_sec_header[sec]));
      },
      // Item row
      [&](int sec, int item, int y, bool sel, int reserve) {
        _reserve = reserve;
        int r = renderItem(display, _items[_sec_start[sec] + item], y, sel);
        if (r > 0) mq_delay = r;
      });

    if (_picker.menu.active) _picker.menu.render(display);
    if (_prune_confirm.active) _prune_confirm.render(display);
    if (_pos_menu.active) _pos_menu.render(display);
    if (_reset_confirm.active) _reset_confirm.render(display);
    if (_clock_confirm.active) _clock_confirm.render(display);

    return (mq_delay > 0 && mq_delay < 2000) ? mq_delay : 2000;
  }

  // One button: a long press on a value with more than two options (or a
  // number) edits it; a switch or an action takes it as Enter.
  bool valueRow() override {
#if FEAT_KID_MODE
    if (_task->kidModeActive()) return false;
#endif
    if (_scope_mgmt_active || _editor.active() || _clock_ed.active || _clock_confirm.active || _picker.menu.active || _pos_menu.active ||
        _reset_confirm.active || _prune_confirm.active || !_task->getNodePrefs()) return false;
    const int item = currentItem();
    if (item >= SCHEMA_ITEM) {
      const settings::Setting& st = settings::ALL[item - SCHEMA_ITEM];
      return isBar(st) || (st.option && st.count > 2);
    }
    return item == TX_POWER || item == CUSTOM_SF || item == CUSTOM_BW || item == CUSTOM_CR;
  }
  EditMode editMode() override { return _editor.active() || _clock_ed.active ? EDIT_DIGITS : EDIT_NONE; }

  bool handleInput(char c) override {
    NodePrefs* p = _task->getNodePrefs();

    // Keyboard editing mode for message slots
    if (_edit_slot >= 0) {
      auto res = _kb->handleInput(c);
      if (res == KeyboardWidget::DONE) {
        if (p) {
          textfit::copy(p->custom_msgs[_edit_slot], sizeof(p->custom_msgs[0]), _kb->buf);
          _dirty = true;
        }
        _edit_slot = -1;
      } else if (res == KeyboardWidget::CANCELLED) {
        _edit_slot = -1;
      }
      return true;
    }

    // Keyboard editing mode for the device name
    if (_edit_name) {
      auto res = _kb->handleInput(c);
      if (res == KeyboardWidget::DONE) {
        if (p) {
          textfit::copy(p->node_name, sizeof(p->node_name), _kb->buf);
          _dirty = true;   // savePrefsIfDirty on exit; getNodeName()/self-advert read node_name live
        }
        _edit_name = false;
      } else if (res == KeyboardWidget::CANCELLED) {
        _edit_name = false;
      }
      return true;
    }

    // Keyboard editing mode for the lock-screen password
    if (_edit_lock_pass) {
      auto res = _kb->handleInput(c);
      bool close = (res == KeyboardWidget::CANCELLED);
      if (res == KeyboardWidget::DONE) {
        // Entered twice: a typo here would lock the owner out.
        if (strlen(_kb->buf) < 4) {
          _kb->prompt = TR("Min 4");
        } else if (!_lock_pass_first[0]) {
          strncpy(_lock_pass_first, _kb->buf, sizeof(_lock_pass_first) - 1);
          _lock_pass_first[sizeof(_lock_pass_first) - 1] = '\0';
          beginPinEntry(TR("Again"));
        } else if (strcmp(_lock_pass_first, _kb->buf) != 0) {
#if FEAT_KID_MODE
          kidmode::scrub(_lock_pass_first, sizeof(_lock_pass_first));
#else
          _lock_pass_first[0] = '\0';
#endif
          beginPinEntry(TR("No match"));
        } else {
          if (p) {
            _task->setNodeLockPassword(_kb->buf);
            the_mesh.savePrefs();   // now, not on leaving: a PIN must survive a power-off right after
          }
          close = true;
        }
      }
      if (close) {
#if FEAT_KID_MODE
        cancelPinSetup();
#else
        _edit_lock_pass = false;
        _lock_pass_first[0] = '\0';
#endif
      }
      return true;
    }

    // Privacy > Position typed in: "lat, lon"
    if (_edit_pos) {
      auto res = _kb->handleInput(c);
      if (res == KeyboardWidget::DONE) {
        int32_t lat, lon;
        if (geo::parseLatLon(_kb->buf, lat, lon) && (lat || lon)) {
          _task->core().setFixedPosition(lat, lon);
          _edit_pos = false;
        } else {
          _kb->prompt = TR("Lat, lon?");   // stays open to fix it
        }
      } else if (res == KeyboardWidget::CANCELLED) {
        _edit_pos = false;
      }
      return true;
    }

    // Privacy > BT PIN: six digits, or nothing for a random one
    if (_edit_ble_pin) {
      auto res = _kb->handleInput(c);
      if (res == KeyboardWidget::DONE) {
        uint32_t pin = (uint32_t)strtoul(_kb->buf, nullptr, 10);
        if ((_kb->buf[0] && strlen(_kb->buf) != 6) || !_task->core().setBlePin(pin)) {
          _kb->prompt = TR("6 digits");
        } else {
          _edit_ble_pin = false;
          _task->showAlert(TR("From next start"), 1200);
        }
      } else if (res == KeyboardWidget::CANCELLED) {
        _edit_ble_pin = false;
      }
      return true;
    }

    // Keyboard editing mode for adding/renaming a scope-list entry
    if (_scope_rename_idx != -2) {
      auto res = _kb->handleInput(c);
      if (res == KeyboardWidget::DONE) {
        const char* said = _scope_rename_idx == -1 ? radioctl::addScope(_kb->buf)
                                                   : radioctl::renameScope((uint8_t)_scope_rename_idx, _kb->buf);
        if (said) _task->showAlert(said, 1200);
        _scope_rename_idx = -2;
      } else if (res == KeyboardWidget::CANCELLED) {
        _scope_rename_idx = -2;
      }
      return true;
    }

    if (_scope_mgmt_active) {
      const ScopeList& sl = the_mesh.scopeList();
      if (_scope_delete_confirm_active) {
        auto res = _scope_action_menu.handleInput(c);
        if (res == PopupMenu::SELECTED && _scope_action_menu.selectedIndex() == 0) {   // "Delete"
          the_mesh.removeScope((uint8_t)_scope_action_idx);
          if (_scope_mgmt_sel > sl.totalCount()) _scope_mgmt_sel = sl.totalCount();
        }
        if (res != PopupMenu::NONE) _scope_delete_confirm_active = false;
        return true;
      }
      if (_scope_action_menu.active) {
        auto res = _scope_action_menu.handleInput(c);
        if (res == PopupMenu::SELECTED) {
          int sel = _scope_action_menu.selectedIndex();
          if (sel == 0) {                                   // Set as default
            // DMs, the relay's primary slot and every channel left on
            // "Default" follow it; the list marks it [default].
            the_mesh.setDefaultScope((uint8_t)_scope_action_idx);
          } else if (sel == 1 && _scope_action_idx >= 1) {  // Rename
            _scope_rename_idx = _scope_action_idx;
            _kb->begin(sl.name((uint8_t)_scope_action_idx), 23);
            _kb->prompt = TR("Scope");
            _kb->clearPlaceholders();
          } else if (sel == 2 && _scope_action_idx >= 1) {  // Delete -- confirm first
            _scope_action_menu.beginConfirm(TR("Delete scope?"), TR("Delete"));
            _scope_delete_confirm_active = true;
          }
        }
        return true;
      }
      if (c == KEY_CANCEL) { _scope_mgmt_active = false; return true; }
      int total = sl.totalCount() + 1;
      if (c == KEY_UP)   { _scope_mgmt_sel = (_scope_mgmt_sel > 0) ? _scope_mgmt_sel - 1 : total - 1; return true; }
      if (c == KEY_DOWN) { _scope_mgmt_sel = (_scope_mgmt_sel + 1 < total) ? _scope_mgmt_sel + 1 : 0; return true; }
      if (c == KEY_ENTER) {
        if (_scope_mgmt_sel == sl.totalCount() && sl.count >= ScopeList::MAX_SCOPE_ENTRIES) {
          _task->showAlert(TR("The list is full"), 1200);   // before a name is typed for nothing
        } else if (_scope_mgmt_sel == sl.totalCount()) {   // "+ Add scope"
          _scope_rename_idx = -1;
          _kb->begin("", 23);
          _kb->prompt = TR("Scope");
          _kb->clearPlaceholders();
        } else {
          _scope_action_idx = _scope_mgmt_sel;
          bool is_named = _scope_action_idx >= 1;
          _scope_action_menu.begin(TR("Scope"), is_named ? 3 : 1);
          _scope_action_menu.addItem(TR("Set as default"));
          if (is_named) { _scope_action_menu.addItem(TR("Rename")); _scope_action_menu.addItem(TR("Delete")); }
        }
        return true;
      }
      return true;   // list has focus -- swallow anything else rather than falling through
    }

    // Display > Clock: the date and time, then the ask if it goes back
    if (_clock_confirm.active) {
      auto res = _clock_confirm.handleInput(c);
      if (res == PopupMenu::SELECTED && _clock_confirm.selectedIndex() == 0)
        setClockNow(_clock_pending, UiCore::clockBackBy(_clock_pending));
      return true;
    }
    if (_clock_ed.active) {
      if (_clock_ed.handleInput(c) == DateTimeEditor::DONE && p) {
        const DateTimeEditor& e = _clock_ed;
        uint32_t utc = utcFromLocal(*p, e.year, e.month, e.day, e.hour, e.minute, 0);
        uint32_t back = UiCore::clockBackBy(utc);
        if (!utc || clockrange::tooLate(utc)) _task->showAlert(TR("No such date"), 1200);
        else if (back > UiCore::CLOCK_ASK_BACK) {
          _clock_pending = utc;
          char span[16];
          UiCore::clockBackSpan(span, sizeof(span), back);
          textfit::fmt(_clock_confirm_title, sizeof(_clock_confirm_title), TR("Clock %s back?"), span);
          _clock_confirm.beginConfirm(_clock_confirm_title, TR("Set, adverts wait"));
        } else setClockNow(utc, back);
      }
      return true;
    }

    // Digit-by-digit Freq editor
    if (_editor.active()) {
      if (_editor.handleFreqInput(c) && p) { _task->applyRadioParams(); _dirty = true; }
      return true;
    }

    // Keyboard editing mode for naming a new saved preset
    if (_picker.saving) {
      auto res = _kb->handleInput(c);
      if (res == KeyboardWidget::DONE) {
        if (p && _picker.save(p, _kb->buf, radioTarget(p))) {
          _dirty = true;
        }
        _picker.saving = false;
      } else if (res == KeyboardWidget::CANCELLED) {
        _picker.saving = false;
      }
      return true;
    }

    // Radio preset popup (and its "delete a saved preset" sub-list)
    if (_picker.menu.active) {
      auto res = _picker.menu.handleInput(c);
      if (res == PopupMenu::SELECTED && p) {
        switch (_picker.onSelected(_picker.menu.selectedIndex(), p, radioTarget(p))) {
          case RadioPresetPicker::START_SAVE:
            _kb->begin("", (int)sizeof(p->user_radio_presets[0].name) - 1);
            _kb->prompt = TR("Preset name");
            _kb->clearPlaceholders();   // {loc}/{time} are for messages, not preset names
            break;
          case RadioPresetPicker::APPLIED:
            _task->applyRadioParams();
            _dirty = true;
            break;
          case RadioPresetPicker::DELETED:
            _dirty = true;
            break;
          case RadioPresetPicker::NONE:
            break;
        }
      } else if (res == PopupMenu::CANCELLED) {
        _picker.cancel();
      }
      return true;
    }

    // Privacy > Position menu, and its waypoint list
    if (_pos_menu.active) {
      auto res = _pos_menu.handleInput(c);
      if (res == PopupMenu::SELECTED) {
        int sel = _pos_menu.selectedIndex();
        const WaypointModel& wp = _task->core().waypoints;
        if (_pos_pick_wp) {
          if (sel < wp.count()) _task->core().setFixedPosition(wp.at(sel).lat_1e6, wp.at(sel).lon_1e6);
          _pos_pick_wp = false;
        } else if (sel == 0) {   // Type in
          int32_t lat, lon;
          char cur[32] = "";
          if (_task->core().fixedPosition(lat, lon)) geo::fmtLatLon(cur, sizeof(cur), lat, lon, true);
          _edit_pos = true;
          _kb->begin(cur, 31);
          _kb->prompt = TR("Lat, lon");
          _kb->clearPlaceholders();
        } else if (sel == 1 && wp.count() > 0) {   // From waypoint
          _pos_menu.begin(TR("Waypoint"), 4);
          for (int i = 0; i < wp.count() && i < 24; i++) _pos_menu.addItem(wp.at(i).label[0] ? wp.at(i).label : TR("(unnamed)"));
          _pos_pick_wp = true;
        } else {   // Clear
          _task->core().setFixedPosition(0, 0);
        }
      } else if (res != PopupMenu::NONE) {
        _pos_pick_wp = false;
      }
      return true;
    }

    // System > Factory reset: the second yes erases
    if (_reset_confirm.active) {
      auto res = _reset_confirm.handleInput(c);
      if (res == PopupMenu::SELECTED && _reset_confirm.selectedIndex() == 0) {
        if (_reset_stage == 1) {
          _reset_stage = 2;
          _reset_confirm.beginConfirm(TR("Keys too. Sure?"), TR("Erase"));
          return true;
        }
        _task->core().factoryReset();   // restarts; back here only if the erase failed
        _task->showAlert(TR("Erase failed"), 1400);
      }
      if (res != PopupMenu::NONE) _reset_stage = 0;
      return true;
    }

    // Contacts > "Remove inactive" confirm
    if (_prune_confirm.active) {
      auto res = _prune_confirm.handleInput(c);
#ifdef HIST_FLASH
      if (_selected == DELETE_HISTORY) {
        if (res == PopupMenu::SELECTED && _prune_confirm.selectedIndex() == 0) {   // "Delete"
          _task->core().deleteHistory();
          _task->showAlert(TR("History deleted"), 1400);
        }
        return true;
      }
#endif
      if (res == PopupMenu::SELECTED && _prune_confirm.selectedIndex() == 0) {   // "Remove"
        int n = the_mesh.pruneStaleContacts();
        char msg[48];
        textfit::fmt(msg, sizeof(msg), TRP("Removed %d contact", "Removed %d contacts", n), n);
        _task->showAlert(msg, 1400);
      }
      return true;
    }

    if (c == KEY_CANCEL) {
      _task->savePrefsIfDirty(_dirty);
      _task->gotoHomeScreen();
      return true;
    }

    // Up/down navigation and section fold/unfold live in the shared helper.
    // Enter on an item returns ACTIVATED and falls through to the per-item logic
    // below; left/right are ignored by the helper and likewise fall through.
    AccordionList::Result ar = _acc.handleInput(c);
    if (ar == AccordionList::HANDLED) return true;
    _selected = currentItem();

    bool right = keyIsNext(c);
    bool left  = keyIsPrev(c);
    bool enter = (c == KEY_ENTER);

#if FEAT_KID_MODE
    if (_task->kidModeActive()) {
      if (!(left || right || enter) || _acc.selected().item < 0) return false;
      if (_selected == KID_MODE) _task->beginKidUnlock();
      else _task->showAlert(TR("Kid mode"), 800);
      return true;
    }
#endif

    if (_selected >= SCHEMA_ITEM) {
      if (!p || !(left || right || enter)) return false;
      const settings::Setting& st = settings::ALL[_selected - SCHEMA_ITEM];
      if (isBar(st)) {
        const int v = settings::get(*p, st) + (left ? -1 : 1);
        if (v < 0 || v >= settings::choices(*p, st)) return true;
        settings::set(*p, st, (uint8_t)v);
        if (st.changed) st.changed(_task->core());
      } else {
        settings::step(*p, st, left ? -1 : 1, _task->core());
      }
      _dirty = true;
      return true;
    }

    if (_selected == BUZZER && (left || right || enter)) {
      _task->cycleBuzzerMode();
      _dirty = true;
      return true;
    }
    if (isHomePage(_selected) && p) {
      ensurePageOrderInit(p);
      const int page = homePageAtRow(_selected, p);
      if (left || right) {
        // The page moves to the next row; the highlight goes with it.
        if (movePageInOrder(page, left ? -1 : 1, p)) _acc.follow(_acc.selected().item + (left ? -1 : 1));
        _dirty = true;
        return true;
      }
      if (enter && homePageToggleable(page)) {
        if (!p->home_pages_mask) p->home_pages_mask = NodePrefs::HP_ALL;
        // Set or clear the page's bits together (Status has three).
        if (homePageVisible(page, p)) p->home_pages_mask &= ~homePageBit(page);
        else                          p->home_pages_mask |= homePageBit(page);
        _dirty = true;
        return true;
      }
      return enter;
    }
    if (_selected == TX_POWER && p) {
      if (right && p->tx_power_dbm < radioctl::TX_MAX_DBM) { p->tx_power_dbm++; _task->applyTxPower(); _dirty = true; return true; }
      if (left  && p->tx_power_dbm > radioctl::TX_MIN_DBM) { p->tx_power_dbm--; _task->applyTxPower(); _dirty = true; return true; }
    }
    if (_selected == RADIO_PRESET && p && enter) {
      _picker.open(p, radioTarget(p), TR("Radio Preset"));
      return true;
    }
    // Enter Freq's digit-by-digit editor. Bounds come from the radio driver
    // itself (RadioLib's own validated range for this chip) so a digit can never
    // be nudged to a value setFrequency() would reject.
    if (_selected == CUSTOM_FREQ && p && enter) {
      float min_mhz, max_mhz;
      radio_driver.getFreqBounds(min_mhz, max_mhz);
      _editor.beginFreq(p->freq, min_mhz, max_mhz);
      return true;
    }
    int dir = right ? 1 : (left ? -1 : 0);
    if (_selected == CUSTOM_SF && p && dir && RadioParamsEditor::stepSF(p->sf, dir)) { _task->applyRadioParams(); _dirty = true; return true; }
    if (_selected == CUSTOM_BW && p && dir && RadioParamsEditor::stepBW(p->bw, dir)) { _task->applyRadioParams(); _dirty = true; return true; }
    if (_selected == CUSTOM_CR && p && dir && RadioParamsEditor::stepCR(p->cr, dir)) { _task->applyRadioParams(); _dirty = true; return true; }
#if FEAT_RX_POWERSAVE
    if (_selected == POWER_SAVE && p && (left || right || enter)) {
      if (p->client_repeat) { _task->showAlert(TR("Off while repeating"), 900); return true; }
      p->rx_powersave = (uint8_t)((p->rx_powersave + (left ? 2 : 1)) % 3);
      _task->applyPowerSave();
      if (p->rx_powersave == 2) _task->showAlert(TR("Misses nodes < v1.16"), 1400);
      _dirty = true;
      return true;
    }
#endif
    if (_selected == TX_APC && p && (left || right || enter)) {
      if (p->client_repeat) { _task->showAlert(TR("Off while repeating"), 900); return true; }
      p->tx_apc ^= 1;
      _task->applyApc();
      _dirty = true;
      return true;
    }
    if (_selected == SET_CLOCK && p && enter) {
      struct tm t;
      if (_task->core().localNow(t)) _clock_ed.begin(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
      else _clock_ed.begin(2026, 1, 1, 12, 0);
      return true;
    }
    // Lock PIN: Enter sets one, or clears the one set
    if (_selected == LOCK_PIN && p && enter) {
      if (_task->passwordLockEnabled()) {
        _task->setNodeLockPassword("");
#if FEAT_KID_MODE
        p->kid_mode = 0;
#endif
        the_mesh.savePrefs();
      } else {
        _edit_lock_pass = true;
        _lock_pass_first[0] = '\0';
        beginPinEntry(TR("New PIN"));
      }
      return true;
    }
#if FEAT_KID_MODE
    if (p && (left || right || enter)) {
      if (_selected == KID_CHANNEL) {
        // Cycle -1 (None) and configured non-empty channel slots.
        const uint8_t cur_u = the_mesh.kidAllowedChannel();
        int cand = (cur_u == NodePrefs::NO_CHANNEL) ? -1 : (int)cur_u;
        for (int k = 0; k <= MAX_GROUP_CHANNELS; k++) {
          cand += left ? -1 : 1;
          if (cand < -1) cand = MAX_GROUP_CHANNELS - 1;
          else if (cand >= MAX_GROUP_CHANNELS) cand = -1;
          if (the_mesh.setKidChannel(cand)) break;
        }
        _dirty = true;
        return true;
      }
      if (_selected == KID_MODE) {
        const kidmode::EnableErr err = _task->core().setKidMode(true);
        if (err != kidmode::ENABLE_OK) {
          _task->showAlert(err == kidmode::ENABLE_NO_PIN ? TR("Set screen PIN first") : TR("Pick kid channel first"), 1500);
        }
        return true;
      }
    }
#endif
    if (_selected == DEVICE_NAME && p && enter) {
      _edit_name = true;
      _kb->begin(the_mesh.getNodeName(), (int)sizeof(p->node_name) - 1);
      _kb->prompt = TR("Node name");
      _kb->clearPlaceholders();   // a device name is literal, not a message
      return true;
    }
    if (_selected == SCOPE_NAME && p && enter) {
      _scope_mgmt_active = true;
      _scope_mgmt_sel = 0;
      _scope_mgmt_scroll = 0;
      return true;
    }
    if (_selected == BATT_CURVE && enter) {
      _keep_place = true;   // back from it to this row, not a folded list
      _task->savePrefsIfDirty(_dirty);
      _task->gotoBatteryCurve();
      return true;
    }
    if (_selected == REBOOT && enter) {
      _task->showAlert(TR("Restarting..."), 800);
      _task->shutdown(true);   // flushes prefs/RTC/contacts/trail, then reboots -- single choke point
      return true;
    }
#if defined(GDFU_PROXY) && defined(NRF52_PLATFORM)
    if (_selected == GDFU_PROXY_MODE && enter) {
      _task->showAlert(TR("GDFU proxy..."), 800);
      gdfuProxyRequestBoot();
      _task->shutdown(true);   // flushes like Reboot; the proxy runs until the next reset
      return true;
    }
#endif
    if (_selected == FACTORY_RESET && enter) {
      _reset_stage = 1;
      _reset_confirm.beginConfirm(TR("Erase everything?"), TR("Erase"));
      return true;
    }
    if (_selected == OWN_POSITION && enter) {
      if (_task->core().gpsEnabled()) { _task->showAlert(TR("GPS sets it"), 1200); return true; }
      int32_t lat, lon;
      bool have = _task->core().fixedPosition(lat, lon);
      bool wps = _task->core().waypoints.count() > 0;
      _pos_menu.begin(TR("Position"), 3);
      _pos_menu.addItem(TR("Type in"));
      if (wps) _pos_menu.addItem(TR("From waypoint"));
      if (have) _pos_menu.addItem(TR("Clear"));
      _pos_pick_wp = false;
      return true;
    }
#ifdef BLE_PIN_CODE
    if (_selected == BLE_PIN && enter) {
      _edit_ble_pin = true;
      _kb->beginPin("", 6, false, TR("6 digits, or none"));
      _kb->clearPlaceholders();
      return true;
    }
#endif
    if (_selected == KEYBOARD_TYPE && p && (left || right || enter)) {
      p->keyboard_type ^= 1;
      _dirty = true;
      return true;
    }
    if (_selected == KEYBOARD_MAIN_ALPHABET && p && (left || right || enter)) {
      int idx = p->keyboard_main_alphabet;
      if (right || enter) idx = (idx + 1) % NodePrefs::KB_ALPHABET_COUNT;
      else if (left)      idx = (idx + NodePrefs::KB_ALPHABET_COUNT - 1) % NodePrefs::KB_ALPHABET_COUNT;
      p->keyboard_main_alphabet = (uint8_t)idx;
      _dirty = true;
      return true;
    }
    if (_selected == KEYBOARD_ALPHABET && p && (left || right || enter)) {
      int idx = p->keyboard_alt_alphabet;
      if (right || enter) idx = (idx + 1) % NodePrefs::KB_ALPHABET_COUNT;
      else if (left)      idx = (idx + NodePrefs::KB_ALPHABET_COUNT - 1) % NodePrefs::KB_ALPHABET_COUNT;
      p->keyboard_alt_alphabet = (uint8_t)idx;
      _dirty = true;
      return true;
    }
#if defined(CARDKB_I2C)   // the CardKB only: a built-in keyboard is always Compact (KB_BUILTIN_KEYBOARD)
    if (_selected == KEYBOARD_CARDKB_COMPACT && p && (left || right || enter)) {
      p->keyboard_cardkb_compact ^= 1;
      _dirty = true;
      return true;
    }
#endif
#if UI_EXT_KEYBOARD
    if (_selected == KEYBOARD_CYRILLIC && p && (left || right || enter)) {
      const int n = kbd::CYR_LAYOUT_COUNT;
      p->keyboard_cyrillic = (uint8_t)((p->keyboard_cyrillic + (left ? n - 1 : 1)) % n);
      _dirty = true;
      return true;
    }
#endif
#if UI_EXT_KEYBOARD
    if (_selected == KEYBOARD_ALT_LETTERS && p && (left || right || enter)) {
      const int n = kbd::ALT_SETTING_COUNT;
      p->keyboard_alt_letters = (uint8_t)((p->keyboard_alt_letters + (left ? n - 1 : 1)) % n);
      _dirty = true;
      return true;
    }
#endif
#if FEAT_DISPLAY_ROTATION_SETTING
    if (_selected == ROTATION && p && (left || right || enter)) {
#if DISPLAY_ROTATION_QUARTERS
      p->display_rotation = (uint8_t)((p->display_rotation + (left ? 3 : 1)) & 3);   // a square panel: any quarter turn
#else
      p->display_rotation ^= 2;   // the build's shape, either way up
#endif
      _task->applyRotation();
      _dirty = true;
      return true;
    }
#endif
#if FEAT_JOYSTICK_ROTATION_SETTING
    if (_selected == JOY_ROTATION && p && (left || right || enter)) {
      p->joystick_rotation = (p->joystick_rotation + (left ? 3 : 1)) & 3;
      _dirty = true;
      return true;
    }
#endif
#if FEAT_FULL_REFRESH_SETTING
    if (_selected == EINK_FULL_REFRESH && p && (left || right || enter)) {
      int idx = p->eink_full_refresh_every;
      if (idx >= EINK_FULL_REFRESH_COUNT) idx = 0;
      idx = (idx + (left ? EINK_FULL_REFRESH_COUNT - 1 : 1)) % EINK_FULL_REFRESH_COUNT;
      p->eink_full_refresh_every = idx;
      _task->applyFullRefreshInterval();
      _dirty = true;
      return true;
    }
    if (_selected == EINK_PANEL_SLEEP && p && (left || right || enter)) {
      p->eink_panel_sleep = p->eink_panel_sleep ? 0 : 1;
      _task->applyFullRefreshInterval();   // also hands the display Panel sleep
      _dirty = true;
      return true;
    }
#endif
    if (_selected == DM_FILTER && p && (left || right || enter)) {
      p->dm_show_all = p->dm_show_all ? 0 : 1;
      _dirty = true;
      return true;
    }
    if (_selected == CH_FILTER && p && (left || right || enter)) {
      p->ch_fav_only = p->ch_fav_only ? 0 : 1;
      _dirty = true;
      return true;
    }
    if (_selected == ROOM_FILTER && p && (left || right || enter)) {
      p->room_fav_only = p->room_fav_only ? 0 : 1;
      _dirty = true;
      return true;
    }
    if (_selected == PRUNE_NOW && enter) {
      int n = the_mesh.countStaleContacts();
      if (n == 0) {
        // Two different "nothing happened" reasons, told apart so the row
        // doesn't look broken when the threshold simply isn't set yet.
        _task->showAlert(p && p->contact_expiry_idx == 0 ? TR("Expire is Off") : TR("No inactive contacts"), 1400);
      } else {
        textfit::fmt(_prune_confirm_title, sizeof(_prune_confirm_title), TRP("Remove %d contact?", "Remove %d contacts?", n), n);
        _prune_confirm.beginConfirm(_prune_confirm_title, TR("Remove"));
      }
      return true;
    }
#ifdef HIST_FLASH
    if (_selected == DELETE_HISTORY && enter) {
      _prune_confirm.beginConfirm(TR("Delete all messages?"), TR("Delete"));
      return true;
    }
#endif
    if (isMsgSlot(_selected) && enter) {
      int slot = msgSlotIndex(_selected);
      _edit_slot = slot;
      // Bound to the custom_msgs store (140 B) so the wider keyboard buffer
      // can't overflow it on save.
      _kb->begin(p ? p->custom_msgs[slot] : "",
                p ? (int)sizeof(p->custom_msgs[slot]) - 1 : KB_MAX_LEN);
      _kb->prompt = TR("Quick msg");
      kbAddSensorPlaceholders(*_kb, &sensors);
      return true;
    }
    return false;
  }
};

#if FEAT_FULL_REFRESH_SETTING
const char* SettingsScreen::EINK_FULL_REFRESH_LABELS[5] = { TRN("Off"), "5", "10", "20", "30" };
#endif
