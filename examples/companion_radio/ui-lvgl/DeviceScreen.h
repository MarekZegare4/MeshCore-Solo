#pragma once
#include "../TextFit.h"
// Device-level pieces from ui-new's Settings > System and Home:
//  - node name (Settings > System > Name), reboot / power off (Settings > System);
//  - lock screen (Settings > Display > Lock screen, NodePrefs::auto_lock):
//    once the screen turns off, waking shows a clock card and nothing reacts
//    until "slide to unlock" -- against touches in a pocket; with a screen PIN
//    (NodePrefs, ui-core/ScreenLock.h) the card always comes up, also after a reboot, and
//    asks for the PIN on a keypad instead of the slider;
//  - favourites dial (Home > Favourites, NodePrefs::favourite_contacts): six
//    slots holding a contact, room or channel; tap opens it, hold changes /
//    removes it; "Pin" in a conversation's / channel's options puts it on one.
// Slot storage is ui-core/Favourites.h, names contactctl::favName, shared
// with ui-new's dial.
//
// Single-TU fragment: included at the end of ui-lvgl/UITask.cpp.

namespace devview {

static lv_obj_t* s_lock = nullptr;        // lock overlay (lv_layer_top)
static lv_obj_t* s_lock_clock = nullptr;
static lv_obj_t* s_lock_date = nullptr;
static lv_obj_t* s_lock_unread = nullptr;
static lv_obj_t* s_lock_slider = nullptr;
static lv_obj_t* s_pin_dots = nullptr;    // lock card / setup popup: one dot per digit typed
static lv_obj_t* s_pin_msg = nullptr;     // "Wrong PIN" / "Try again in 30 s" / setup step
static const uint8_t PIN_MIN = 4, PIN_MAX = 8;
static const char* const PIN_MAP[] = { "1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n",
                                       LV_SYMBOL_BACKSPACE, "0", LV_SYMBOL_OK, "" };
static const char* const PIN_KEYS_MAP[] = { "1", "2", "3", "4", "5", LV_SYMBOL_BACKSPACE, "\n", "6", "7", "8", "9", "0", LV_SYMBOL_OK, "" };   // for arrow keys: two rows, few presses apart
static lv_obj_t* s_pin_keys = nullptr;    // that one, while it's up

static int s_fav_slot = -1;               // slot the hold / pick popup is about
static const int PICK_MAX = 128;
static uint8_t (*s_pick_keys)[PUB_KEY_SIZE] = psramBuf<uint8_t[PUB_KEY_SIZE]>(PICK_MAX);
enum : int { PICK_CONTACT = 100 };        // pick codes: channel index, or PICK_CONTACT + row

// "Pin" from an options popup: what gets pinned.
static bool s_pin_channel = false;
static uint8_t s_pin_ch = 0;
static uint8_t s_pin_key[PUB_KEY_SIZE];

enum : uint8_t { F_CHANGE, F_REMOVE };
enum : uint8_t { PAD_LOCK = 0, PAD_SETUP = 1, PAD_KID = 2 };
#if FEAT_KID_MODE
static lv_obj_t* s_kid_unlock = nullptr;
#endif

}  // namespace devview

static void onNodeName(lv_event_t* e)    { (void)e; s_ui->nodeNamePopup(); }
static void onNodeNameKb(lv_event_t* e)  { s_ui->nodeNameDone(lv_event_get_code(e) == LV_EVENT_READY); }
static void onPowerRow(lv_event_t* e)    { s_ui->powerPopup((uintptr_t)lv_event_get_user_data(e) != 0); }
static void onPowerGo(lv_event_t* e)     { s_ui->shutdown((uintptr_t)lv_event_get_user_data(e) != 0); }
static void onFavTap(lv_event_t* e) { s_ui->favTap((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onFavHold(lv_event_t* e) {
  lv_indev_wait_release(lv_indev_active());   // the hold isn't also a tap that opens it
  s_ui->favHold((int)(uintptr_t)lv_event_get_user_data(e));
}
static void onFavAction(lv_event_t* e) { s_ui->favAction((uint8_t)(uintptr_t)lv_event_get_user_data(e)); }
static void onFavPick(lv_event_t* e)   { s_ui->favPick((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onPinSlot(lv_event_t* e)   { s_ui->pinTo((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onPinPad(lv_event_t* e) {
  lv_obj_t* m = (lv_obj_t*)lv_event_get_target(e);
  const char* k = lv_buttonmatrix_get_button_text(m, lv_buttonmatrix_get_selected_button(m));
  if (!k) return;
  const uintptr_t mode = (uintptr_t)lv_event_get_user_data(e);
#if FEAT_KID_MODE
  if (mode == devview::PAD_KID) { s_ui->kidUnlockKey(k); return; }
#endif
  if (mode == devview::PAD_SETUP) s_ui->pinSetupKey(k); else s_ui->pinKey(k);
}
static void onPinSetup(lv_event_t* e)  { (void)e; s_ui->pinSetupPopup(); }
static void onPinRemove(lv_event_t* e) { (void)e; s_ui->pinRemove(); }
#if FEAT_KID_MODE
static void onKidChannel(lv_event_t* e)     { (void)e; s_ui->kidChannelPopup(); }
static void onKidChannelPick(lv_event_t* e) { s_ui->kidChannelPick((int)(intptr_t)lv_event_get_user_data(e)); }
static void onKidModeRow(lv_event_t* e)     { (void)e; s_ui->kidModeRowTap(); }
#endif

namespace devview {
// The digit keypad (1-9, backspace, 0, OK) under a row of dots.
static lv_obj_t* pinPad(lv_obj_t* parent, uint8_t mode, int w, int h) {
  s_pin_dots = label(parent, "", THEME_FONT_LARGE, theme::TEXT);
  lv_obj_set_style_text_letter_space(s_pin_dots, 6, 0);
  lv_obj_set_height(s_pin_dots, 22);
  lv_obj_add_event_cb(s_pin_dots, [](lv_event_t* e) {
    if (s_pin_dots == lv_event_get_current_target_obj(e)) s_pin_dots = nullptr;
  }, LV_EVENT_DELETE, NULL);
  s_pin_msg = label(parent, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_obj_add_event_cb(s_pin_msg, [](lv_event_t* e) {
    if (s_pin_msg == lv_event_get_current_target_obj(e)) s_pin_msg = nullptr;
  }, LV_EVENT_DELETE, NULL);
  lv_obj_t* m = lv_buttonmatrix_create(parent);
  lv_buttonmatrix_set_map(m, keysUi() ? PIN_KEYS_MAP : PIN_MAP);
  if (keysUi()) {
    w = LV_PCT(100);
    h = 80;
    s_pin_keys = m;
    lv_obj_add_event_cb(m, [](lv_event_t* e) { if (s_pin_keys == lv_event_get_current_target_obj(e)) s_pin_keys = nullptr; }, LV_EVENT_DELETE, NULL);
  }
  lv_obj_set_size(m, w, h);
  lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(m, 0, 0);
  lv_obj_set_style_pad_all(m, 0, 0);
  lv_obj_set_style_pad_gap(m, keysUi() ? 4 : 6, 0);
  lv_obj_set_style_bg_color(m, lv_color_hex(theme::SURFACE), LV_PART_ITEMS);
  lv_obj_set_style_bg_color(m, lv_color_hex(theme::SURFACE_2), theme::partState(LV_PART_ITEMS, LV_STATE_PRESSED));
  lv_obj_set_style_text_font(m, THEME_FONT_LARGE, LV_PART_ITEMS);
  lv_obj_set_style_text_color(m, lv_color_hex(theme::TEXT), LV_PART_ITEMS);
  lv_obj_set_style_radius(m, theme::RADIUS, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
  lv_obj_add_event_cb(m, onPinPad, LV_EVENT_VALUE_CHANGED, (void*)(uintptr_t)mode);
  return m;
}

static void showDots(const char* entry) {
  if (!s_pin_dots) return;
  char d[PIN_MAX * 3 + 1] = "";
  for (size_t i = 0; entry[i] && i < PIN_MAX; i++) strcat(d, "\xE2\x80\xA2");   // U+2022 bullet
  lv_label_set_text(s_pin_dots, d);
}

// Digit / backspace into `entry`; true when OK was pressed.
static bool pinEdit(char* entry, const char* key) {
  size_t n = strlen(entry);
  if (!strcmp(key, LV_SYMBOL_BACKSPACE)) { if (n) entry[n - 1] = '\0'; }
  else if (!strcmp(key, LV_SYMBOL_OK)) return true;
  else if (key[0] >= '0' && key[0] <= '9' && !key[1] && n < PIN_MAX) { entry[n] = key[0]; entry[n + 1] = '\0'; }
  showDots(entry);
  return false;
}
}  // namespace devview

// ── Node name, reboot, power off ──────────────────────────────────────────────

void UITask::nodeNamePopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!_prefs) return;
  TextEntry t = { TR("Node name"), onNodeNameKb };
  t.hint = TR("Shown to others in adverts");
  t.text = the_mesh.getNodeName();
  t.max_bytes = sizeof(_prefs->node_name) - 1;
  navTextEntry(t);
}

void UITask::nodeNameDone(bool ok) {
  if (ok && _nav_ta && _prefs) {
    const char* t = lv_textarea_get_text(_nav_ta);
    if (!t[0]) { showToast(TR("Name can't be empty")); return; }
    snprintf(_prefs->node_name, sizeof(_prefs->node_name), "%s", t);
    prefsSave();   // getNodeName() and the self-advert read node_name live
    showToast(TR("Name saved - others see it with your next advert"), 3000);
  }
  navClosePopup();
  if (ok && _screen == SCR_SETTINGS) buildSettings();
}

void UITask::powerPopup(bool restart) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  confirmBody(navPopupPanel(restart ? TR("Restart?") : TR("Power off?"), false),
              restart ? TR("Restarts the device. Messages and settings are kept.")
                      : TR("Turns the device off. Messages and settings are kept; no messages arrive while it is off."),
              restart ? i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Restart")) : i18n::Join(LV_SYMBOL_POWER "  ", TR("Power off")), onPowerGo, restart ? 1 : 0);
}

// ── Lock screen ───────────────────────────────────────────────────────────────

// Grows to push what follows to the bottom of a flex column.
static void flexFill(lv_obj_t* parent) {
  lv_obj_t* f = lv_obj_create(parent);
  lv_obj_remove_style_all(f);
  lv_obj_set_width(f, 1);
  lv_obj_set_flex_grow(f, 1);
}

static void onHoldDraw(lv_event_t* e) {
  lv_obj_t* s = lv_event_get_target_obj(e);
  drawHeld(lv_event_get_layer(e), s, lv_slider_get_value(s), (uint32_t)(uintptr_t)lv_event_get_user_data(e), theme::RADIUS);
}

static const int SLIDE_W = 264;
// A slide to confirm: a round knob in a track, `text` on it. Not clickable:
// slidePoll() drives it, so that a tap on the track doesn't jump to the end.
static lv_obj_t* slideBar(lv_obj_t* parent, const char* text, uint32_t knob) {
  lv_obj_t* s = lv_slider_create(parent);
  lv_obj_set_size(s, SLIDE_W, 48);
  lv_slider_set_range(s, 0, 100);
  lv_obj_set_style_anim_duration(s, 0, 0);   // no lag behind the finger
  lv_obj_set_style_bg_color(s, lv_color_hex(theme::SURFACE), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(s, 24, LV_PART_MAIN);   // half the track: the knob's centre stops short of its ends
  lv_obj_set_style_bg_opa(s, LV_OPA_TRANSP, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s, lv_color_hex(knob), LV_PART_KNOB);
  lv_obj_set_style_pad_all(s, -4, LV_PART_KNOB);   // inside the track
  lv_obj_set_style_shadow_width(s, 0, LV_PART_KNOB);
  lv_obj_set_style_bg_image_src(s, LV_SYMBOL_RIGHT, LV_PART_KNOB);
  lv_obj_set_style_text_font(s, THEME_FONT_BODY, LV_PART_KNOB);
  lv_obj_set_style_text_color(s, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
  lv_obj_set_clickable(s, false);
  if (keysUi()) {   // no knob to take: a field that fills while OK is held
    lv_obj_set_size(s, lv_display_get_horizontal_resolution(NULL) - 2 * theme::PAD, 40);   // as wide as the cards
    lv_obj_set_style_radius(s, theme::RADIUS, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(s, onHoldDraw, LV_EVENT_DRAW_POST, (void*)(uintptr_t)knob);
    lv_obj_set_style_bg_opa(s, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_bg_image_src(s, NULL, LV_PART_KNOB);
    lv_obj_center(label(s, text, THEME_FONT_BODY, theme::TEXT));
    return s;
  }
  lv_obj_center(label(s, text, THEME_FONT_BODY, theme::TEXT_MUTED));   // fades as the knob comes (slidePoll)
  return s;
}

static void slideText(lv_obj_t* s, int32_t v) {
  if (keysUi()) return;
  const int32_t opa = LV_OPA_COVER - v * LV_OPA_COVER / 60;
  lv_obj_set_style_opa(lv_obj_get_child(s, 0), opa < 0 ? 0 : (lv_opa_t)opa, 0);
}

// True once, when a drag that began on the knob reached the end and let go;
// short of the end the knob springs back.
struct SlideDrag { bool dragging = false, was_down = false; };
static bool slidePoll(lv_obj_t* s, SlideDrag& d) {
  lv_indev_t* in = lv_indev_get_next(NULL);
  if (!s || !in) { d = SlideDrag(); return false; }
  bool down = lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED;
  lv_point_t p;
  lv_indev_get_point(in, &p);
  lv_area_t a;
  lv_obj_get_coords(s, &a);
  int32_t knob = lv_area_get_height(&a);   // round knob, as tall as the track
  if (down && !d.was_down) {               // a drag starts on the knob only
    d.dragging = p.y >= a.y1 - 10 && p.y <= a.y2 + 10 && p.x <= a.x1 + knob + 16;
    if (d.dragging) lv_anim_delete(s, anim::setSlider);
  }
  d.was_down = down;
  if (!down) {
    if (!d.dragging) return false;
    d.dragging = false;
    int32_t v = lv_slider_get_value(s);
    if (v >= 100) return true;
    if (v > 0) anim::run(s, anim::setSlider, v, 0, anim::SPRING_MS);
    slideText(s, 0);
    return false;
  }
  if (!d.dragging) return false;
  int32_t span = lv_area_get_width(&a) - knob;
  int32_t v = span > 0 ? (p.x - a.x1 - knob / 2) * 100 / span : 0;
  v = v < 0 ? 0 : v >= 92 ? 100 : v;       // snaps to the end: let go to confirm
  lv_slider_set_value(s, v, LV_ANIM_OFF);
  slideText(s, v);
  return false;
}

// The date and the unread, or the unread and the receiver: in one line, centred.
static lv_obj_t* lockRow(lv_obj_t* parent) {
  lv_obj_t* r = lv_obj_create(parent);
  lv_obj_remove_style_all(r);
  lv_obj_set_clickable(r, false);
  lv_obj_set_size(r, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, 14, 0);
  lv_obj_set_style_pad_row(r, 4, 0);
  return r;
}

// From sleep() when the lock is on. Built while the screen is dark, so waking
// shows it straight away.
void UITask::lockScreen() {
  using namespace devview;
  if (s_lock) return;
#if FEAT_KID_MODE
  clearPinBuffers();
#endif
  navClosePopup();
  s_pin_dots = s_pin_msg = nullptr;
  setKeyboardVisible(false);
  s_lock = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(s_lock);
  lv_obj_set_size(s_lock, LV_PCT(100), lv_display_get_vertical_resolution(NULL) - theme::STATUS_H);
  lv_obj_set_pos(s_lock, 0, theme::STATUS_H);   // the status bar stays visible
  s_sb_lock = true;   // up over a title bar too
  statusBarSync();
  lv_obj_set_style_bg_color(s_lock, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_bg_opa(s_lock, LV_OPA_COVER, 0);
  lv_obj_set_clickable(s_lock, true);   // swallows every touch but the slider's
  lv_obj_set_scrollable(s_lock, false);
  lv_obj_set_flex_flow(s_lock, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(s_lock, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_top(s_lock, 18, 0);
  lv_obj_set_style_pad_row(s_lock, 4, 0);
#if FEAT_KID_MODE
  const bool need_pin = kidmode::screenUnlockNeedsPin(_prefs);
#else
  const bool need_pin = pinSet();
#endif
  if (need_pin) {   // compact card: the time and unread on one line, the keypad below
    lv_obj_set_style_pad_top(s_lock, 4, 0);
    lv_obj_set_style_pad_row(s_lock, 2, 0);
    lv_obj_t* top = lv_obj_create(s_lock);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 14, 0);
    if (keysUi()) lv_obj_set_flex_flow(top, LV_FLEX_FLOW_COLUMN);
    s_lock_clock = keysUi() ? clockFace(top, nullptr, THEME_FONT_TITLE) : clockFace(top, THEME_FONT_LARGE, THEME_FONT_SMALL);
    lv_obj_t* say = keysUi() ? lockRow(top) : top;
    s_lock_unread = label(say, "", THEME_FONT_BODY, theme::ACCENT);
    s_lock_date = nullptr;
    lockcard::make(say, true);
    scrubMem(_pin_entry, sizeof(_pin_entry));
    if (keysUi()) { flexFill(s_lock); lv_obj_set_style_pad_bottom(s_lock, 6, 0); lv_obj_set_style_pad_hor(s_lock, 4, 0); }
    pinPad(s_lock, PAD_LOCK, 228, 124);
    showDots(_pin_entry);
    if (_toast) lv_obj_move_foreground(_toast);
    if (clockview::s_ring && !lv_obj_is_hidden(clockview::s_ring)) lv_obj_move_foreground(clockview::s_ring);
    refreshLock();
    return;
  }
  s_lock_clock = clockFace(s_lock, nullptr, THEME_FONT_TITLE);
  lv_obj_t* say = lockRow(s_lock);
  if (!keysUi()) lv_obj_set_flex_flow(say, LV_FLEX_FLOW_COLUMN);
  s_lock_date = label(say, "", THEME_FONT_BODY, theme::TEXT_MUTED);
  s_lock_unread = label(say, "", THEME_FONT_BODY, theme::ACCENT);
  if (!keysUi()) lv_obj_set_style_pad_top(s_lock_unread, 8, 0);
  flexFill(s_lock);
  lockcard::make(s_lock, false);
  flexFill(s_lock);
  s_lock_slider = slideBar(s_lock, keysUi() ? i18n::Join(UI_SYMBOL_LOCK "  ", TR("Hold OK to unlock")) : (const char*)TR("slide to unlock"), theme::ACCENT);
  lv_obj_set_style_margin_bottom(s_lock_slider, keysUi() ? 12 : 44, 0);   // under a finger: clear of the toast below

  if (_toast) lv_obj_move_foreground(_toast);   // new-message toasts still show
  if (clockview::s_ring && !lv_obj_is_hidden(clockview::s_ring)) lv_obj_move_foreground(clockview::s_ring);
  refreshLock();
}

void UITask::unlockScreen() {
  using namespace devview;
  if (!s_lock) return;
  lv_indev_wait_release(lv_indev_active());   // the slide isn't also a tap underneath
  // The lock's content goes at once and its background fades away as the
  // screen underneath drifts up into place -- the same cheap cover fade as a
  // screen change (Anim.h), which deletes the overlay at the end.
  lv_obj_t* fading = s_lock;
  for (uint32_t i = 0; i < lv_obj_get_child_count(fading); i++)
    lv_obj_set_hidden(lv_obj_get_child(fading, i), true);
  lv_obj_set_clickable(fading, false);
  if (_asleep) lvport::deleteLater(fading);
  else {
    anim::run(fading, anim::setBgOpa, LV_OPA_COVER, LV_OPA_TRANSP, anim::UNLOCK_MS, anim::coverDone);
    if (_body) anim::run(_body, anim::setTy, 12, 0, anim::UNLOCK_MS);
  }
  s_lock = s_lock_clock = s_lock_date = s_lock_unread = s_lock_slider = s_pin_dots = s_pin_msg = nullptr;
  scrubMem(_pin_entry, sizeof(_pin_entry));
  s_sb_lock = false;
  statusBarSync();
  if (_screen == SCR_HOME) refreshHome();
  else if (_screen == SCR_CHATS) refreshChats();   // counts moved on while locked
  else if (_screen == SCR_THREAD) reopenThreadIfUnread();   // on to what came in meanwhile
#if FEAT_KID_MODE
  else if (_map_live_defer && _screen == SCR_MAP && !_asleep) mapLiveBegin();
#endif
}

bool UITask::locked() const { return devview::s_lock != nullptr; }

// From loop() while locked: the knob follows the finger and unlocks when let
// go at the end (a knob let go earlier springs back). Tracked from the touch
// itself, like the Home page swipe -- LVGL stops feeding a pressed widget
// once the finger has moved past its scroll threshold.
void UITask::lockPoll() {
  static SlideDrag s_drag;
  if (slidePoll(devview::s_lock_slider, s_drag)) unlockScreen();
}

// The screen going off: a PIN half set is forgotten, and its popup with it --
// the lock card takes over the dots and the message it writes to.
void UITask::clearPinBuffers() {
#if FEAT_KID_MODE
  kidUnlockClose();
#endif
  if (!devview::s_lock && devview::s_pin_dots) {
    navClosePopup();
    devview::s_pin_dots = devview::s_pin_msg = nullptr;
  }
  scrubMem(_pin_entry, sizeof(_pin_entry));
  scrubMem(_pin_new, sizeof(_pin_new));
  if (devview::s_lock && !devview::s_lock_date && devview::s_pin_dots) devview::showDots(_pin_entry);
}

void UITask::refreshLock() {
  using namespace devview;
#if FEAT_KID_MODE
  if (s_kid_unlock && s_pin_msg) {
    bool was = _pin_tries.block_until != 0;
    if (_pin_tries.blocked()) setTextFmt(s_pin_msg, TR("Too many tries - wait %lu s"), (unsigned long)_pin_tries.secondsLeft());
    else if (was) setText(s_pin_msg, TR("Enter PIN"));
  }
#endif
  if (!s_lock) return;
#if FEAT_KID_MODE
  const bool need_pin = kidmode::screenUnlockNeedsPin(_prefs);
#else
  const bool need_pin = pinSet();
#endif
  if (need_pin == (s_lock_date != nullptr)) {   // the PIN set or taken off meanwhile, over USB: the other card
    lvport::deleteLater(s_lock);
    s_lock = s_lock_clock = s_lock_date = s_lock_unread = s_lock_slider = s_pin_dots = s_pin_msg = nullptr;
    scrubMem(_pin_entry, sizeof(_pin_entry));
    lockScreen();
    return;
  }
  struct tm ti;
  if (localTime(_prefs, ti)) {
    clockFaceSet(s_lock_clock, &ti, _prefs);
    char date[48];
    fmtDate(date, sizeof(date), ti);
    if (s_lock_date) setText(s_lock_date, date);
  }
  int unread = unreadTotal();
  lockCardShow();
  if (!s_lock_date) {   // PIN card: the count next to the clock, the keypad's line
    if (unread > 0) setTextFmt(s_lock_unread, LV_SYMBOL_ENVELOPE " %d", unread);
    else setText(s_lock_unread, "");
    if (!s_pin_msg) return;
    bool was = _pin_tries.block_until != 0;
    if (_pin_tries.blocked()) setTextFmt(s_pin_msg, TR("Too many tries - wait %lu s"), (unsigned long)_pin_tries.secondsLeft());
    else if (was) setText(s_pin_msg, TR("Enter PIN"));
    else if (!lv_label_get_text(s_pin_msg)[0]) setText(s_pin_msg, TR("Enter PIN"));
    return;
  }
  if (keysUi()) {   // with the receiver's card under it, the count beside the date
    const lv_flex_flow_t flow = lockcard::up() ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN;
    lv_obj_t* say = lv_obj_get_parent(s_lock_date);
    if (lv_obj_get_style_flex_flow(say, LV_PART_MAIN) != flow) lv_obj_set_flex_flow(say, flow);
  }
  if (unread > 0 && lockcard::up()) setTextFmt(s_lock_unread, LV_SYMBOL_ENVELOPE " %d", unread);
  else if (unread > 0) setTextFmt(s_lock_unread, i18n::Join(LV_SYMBOL_ENVELOPE "  ", TRP("%d new message", "%d new messages", unread)), unread);
  else setText(s_lock_unread, "");
  if (lv_obj_is_hidden(s_lock_unread) != (unread <= 0)) lv_obj_set_hidden(s_lock_unread, unread <= 0);   // its line to the others
}

// ── Screen PIN ────────────────────────────────────────────────────────────────

// Lock card keypad: the PIN unlocks as soon as it matches (from 4 digits on;
// only its hash is kept, so not its length); OK or a full 8 digits that
// don't match count a miss, and five misses pause entry for 30 s.
void UITask::pinKey(const char* key) {
  using namespace devview;
#if FEAT_KID_MODE
  if (!s_lock || !kidmode::screenUnlockNeedsPin(_prefs)) return;
#else
  if (!s_lock || !pinSet()) return;
#endif
  if (_pin_tries.blocked()) return;
  bool ok = pinEdit(_pin_entry, key);
  size_t n = strlen(_pin_entry);
  if (n >= PIN_MIN && screenlock::check(*_prefs, _pin_entry)) { _pin_tries.ok(); unlockScreen(); return; }
  if (!ok && n < PIN_MAX) {
    if (n && s_pin_msg) lv_label_set_text(s_pin_msg, TR("Enter PIN"));
    return;
  }
  if (!n) return;
  scrubMem(_pin_entry, sizeof(_pin_entry));
  showDots(_pin_entry);
  if (_pin_tries.miss()) {
    refreshLock();
  } else if (s_pin_msg) {
    int left = _pin_tries.left();
    lv_label_set_text_fmt(s_pin_msg, TRP("Wrong PIN - %d try left", "Wrong PIN - %d tries left", left), left);
  }
}

// Settings > Display > Screen PIN: a new PIN typed twice; with one
// set, "Remove" in the header too.
void UITask::pinSetupPopup() {
  using namespace devview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  scrubMem(_pin_entry, sizeof(_pin_entry));
  scrubMem(_pin_new, sizeof(_pin_new));
  lv_obj_t* panel = navPopupPanel(pinSet() ? TR("Change PIN") : TR("Set screen PIN"), true);
  lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(panel, 2, 0);
  if (pinSet()) {   // next to the close button
    lv_obj_t* l;
    headerButton(lv_obj_get_child(panel, 0), i18n::Join(LV_SYMBOL_TRASH " ", TR("Remove")), onPinRemove, 44, &l);
    lv_obj_set_style_text_color(l, lv_color_hex(theme::FAIL), 0);
  }
  pinPad(panel, PAD_SETUP, 228, 116);
  lv_label_set_text(s_pin_msg, i18n::Join(TR("New PIN, 4 to 8 digits, then"), " " LV_SYMBOL_OK));
}

// Return, with the row of digits up: the last one deleted; false: there is none.
bool UITask::pinReturn() {
  using namespace devview;
  if (!s_pin_keys || !_pin_entry[0]) return false;
  pinEdit(_pin_entry, LV_SYMBOL_BACKSPACE);
  return true;
}

void UITask::pinSetupKey(const char* key) {
  using namespace devview;
  if (!s_pin_msg || !pinEdit(_pin_entry, key)) return;
  size_t n = strlen(_pin_entry);
  if (n < PIN_MIN) { lv_label_set_text(s_pin_msg, TR("At least 4 digits")); return; }
  if (!_pin_new[0]) {   // first entry: ask again
    strcpy(_pin_new, _pin_entry);
    scrubMem(_pin_entry, sizeof(_pin_entry));
    showDots(_pin_entry);
    lv_label_set_text(s_pin_msg, i18n::Join(TR("Once more to confirm, then"), " " LV_SYMBOL_OK));
    return;
  }
  if (strcmp(_pin_new, _pin_entry) != 0) {
    scrubMem(_pin_new, sizeof(_pin_new));
    scrubMem(_pin_entry, sizeof(_pin_entry));
    showDots(_pin_entry);
    lv_label_set_text(s_pin_msg, TR("Didn't match - new PIN again"));
    return;
  }
  if (_prefs) {
    screenlock::set(*_prefs, _pin_new, the_mesh.getRNG());
    the_mesh.savePrefs();
  }
  scrubMem(_pin_new, sizeof(_pin_new));
  scrubMem(_pin_entry, sizeof(_pin_entry));
  navClosePopup();
  showToast(TR("PIN set - asked each time the screen wakes"), 3000);
  pinRowRefresh();
}

void UITask::pinRemove() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_prefs) {
    screenlock::clear(*_prefs);
#if FEAT_KID_MODE
    if (_core) _core->setKidMode(false);
    kidScrubPin();
#endif
    the_mesh.savePrefs();
  }
  navClosePopup();
  showToast(TR("PIN removed"));
  pinRowRefresh();
}

#if FEAT_KID_MODE
void UITask::kidChannelPopup() {
  if (kidModeActive() || !_prefs) return;
  lv_obj_t* list = scrollList(navPopupPanel(TR("Kid channel"), true));
  const uint8_t cur = the_mesh.kidAllowedChannel();
  lv_obj_t* none = listRow(list, TR("(none)"), NULL, onKidChannelPick, (void*)(intptr_t)-1);
  if (cur == NodePrefs::NO_CHANNEL) styleSelected(none, true);
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    ChannelDetails ch;
    if (!the_mesh.getChannel(i, ch) || !ch.name[0]) continue;
    lv_obj_t* r = listRow(list, ch.name, NULL, onKidChannelPick, (void*)(intptr_t)i);
    if (cur == (uint8_t)i) styleSelected(r, true);
  }
}

void UITask::kidChannelPick(int idx) {
  if (kidModeActive() || !_prefs) { navClosePopup(); return; }
  if (!the_mesh.setKidChannel(idx < 0 ? -1 : idx)) { navClosePopup(); return; }
  prefsSave();
  navClosePopup();
  pinRowRefresh();
}

void UITask::kidModeRowTap() {
  if (!_core) return;
  if (kidModeActive()) { kidUnlockPopup(); return; }
  const kidmode::EnableErr err = _core->setKidMode(true);
  if (err != kidmode::ENABLE_OK) {
    showToast(err == kidmode::ENABLE_NO_PIN ? TR("Set screen PIN first") : TR("Pick kid channel first"), 2500);
  }
}

bool UITask::kidUnlockOpen() const {
  return devview::s_kid_unlock != nullptr;
}

void UITask::kidUnlockClose() {
  using namespace devview;
  if (!s_kid_unlock) return;
  kidScrubPin();
  if (_nav_overlay == s_kid_unlock) navClosePopup();
  s_kid_unlock = nullptr;
  s_pin_dots = s_pin_msg = nullptr;
}

void UITask::kidUnlockPopup() {
  using namespace devview;
  if (!kidModeActive() || !pinSet()) return;
  kidScrubPin();
  lv_obj_t* panel = navPopupPanel(TR("Unlock kid mode"), true);
  lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(panel, 2, 0);
  s_kid_unlock = _nav_overlay;
  lv_obj_add_event_cb(_nav_overlay, [](lv_event_t* e) {
    if (lv_event_get_target(e) == devview::s_kid_unlock) {
      devview::s_kid_unlock = nullptr;
      devview::s_pin_dots = devview::s_pin_msg = nullptr;
      if (s_ui) s_ui->kidScrubPin();
    }
  }, LV_EVENT_DELETE, NULL);
  pinPad(panel, PAD_KID, 228, 116);
  showDots(_pin_entry);
  if (_pin_tries.blocked())
    lv_label_set_text_fmt(s_pin_msg, TR("Too many tries - wait %lu s"), (unsigned long)_pin_tries.secondsLeft());
  else
    lv_label_set_text(s_pin_msg, TR("Enter PIN"));
}

void UITask::kidUnlockKey(const char* key) {
  using namespace devview;
  if (!s_kid_unlock || !kidModeActive() || !pinSet()) return;
  if (_pin_tries.blocked()) {
    if (s_pin_msg) lv_label_set_text_fmt(s_pin_msg, TR("Too many tries - wait %lu s"), (unsigned long)_pin_tries.secondsLeft());
    return;
  }
  const bool ok = pinEdit(_pin_entry, key);
  const size_t n = strlen(_pin_entry);
  // Check only on explicit OK or PIN_MAX so shorter wrong guesses never act as a length oracle.
  if (!ok && n < PIN_MAX) {
    if (n && s_pin_msg) lv_label_set_text(s_pin_msg, TR("Enter PIN"));
    return;
  }
  if (!n) return;
  const bool match = n >= PIN_MIN && screenlock::check(*_prefs, _pin_entry);
  kidScrubPin();
  showDots(_pin_entry);
  if (match) {
    _pin_tries.ok();
    navClosePopup();
    _core->setKidMode(false);
    showToast(TR("Kid mode off"));
    return;
  }
  if (_pin_tries.miss()) {
    if (s_pin_msg) lv_label_set_text_fmt(s_pin_msg, TR("Too many tries - wait %lu s"), (unsigned long)_pin_tries.secondsLeft());
  } else if (s_pin_msg) {
    int left = _pin_tries.left();
    lv_label_set_text_fmt(s_pin_msg, TRP("Wrong PIN - %d try left", "Wrong PIN - %d tries left", left), left);
  }
}
#endif

// Settings > Display rebuilt (the Screen PIN row, the accent), where it was.
void UITask::pinRowRefresh() {
  if (_screen == SCR_SETTINGS_NAV) rebuildSchemaSettings();
}

// ── Accent colour ─────────────────────────────────────────────────────────────

static void onAccent(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setAccent((int)(uintptr_t)lv_event_get_user_data(e));
}

// A row of colour swatches; the current one ringed.
void UITask::accentRow(lv_obj_t* body) {   // a row of a group: the label over the swatches
  lv_obj_t* card = groupLine(body, false);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(card, 8, 0);
  lv_obj_set_style_pad_bottom(card, 10, 0);
  label(card, TR("Accent colour"), THEME_FONT_BODY, theme::TEXT);
  lv_obj_t* row = lv_obj_create(card);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, LV_PCT(100), 42);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  for (int i = 0; i < theme::ACCENT_COUNT; i++) {
    lv_obj_t* cell = lv_button_create(row);   // the swatch lies on it: where the keys are, the grey shows round the colour (Lit.h)
    lv_obj_set_height(cell, 42);
    lv_obj_set_flex_grow(cell, 1);
    lv_obj_set_style_pad_all(cell, 0, 0);
    lv_obj_set_style_radius(cell, theme::RADIUS_SM, 0);
    lv_obj_set_style_shadow_width(cell, 0, 0);
    lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(cell, onAccent, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
    lv_obj_t* sw = lv_obj_create(cell);
    lv_obj_remove_style_all(sw);
    lv_obj_set_size(sw, 32, 32);
    lv_obj_center(sw);
    lv_obj_set_clickable(sw, false);
    lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(theme::s_light ? theme::ACCENTS[i].light : theme::ACCENTS[i].col), 0);
    bool cur = i == theme::s_accent;
    lv_obj_set_style_border_width(sw, cur ? 3 : 0, 0);
    lv_obj_set_style_border_color(sw, lv_color_hex(theme::TEXT), 0);
    if (cur) lv_obj_center(label(sw, LV_SYMBOL_OK, THEME_FONT_SMALL, theme::ON_ACCENT));
  }
}

// Recolours everything: the theme, the status bar and toast, then this page.
void UITask::setAccent(int idx) {
  if (idx == theme::s_accent) return;
  theme::setAccent(idx);
  lvport::saveAccent(theme::s_accent);
  theme::install(lv_display_get_default());
  if (_toast) lv_obj_set_style_border_color(_toast, lv_color_hex(theme::EDGE), 0);
  _status_sig[0] = '\0';   // icons in the accent rebuilt
  refreshStatusBar();
  pinRowRefresh();
}

// ── Favourites card (Home, left of the main page) ─────────────────────────────

// The six slots, three to a row, into `grid` (a wrapping row).
void UITask::favGrid(lv_obj_t* grid) {
  int w = (lv_display_get_horizontal_resolution(NULL) - 2 * theme::PAD - 2 * homeGap()) / 3;
  for (int s = 0; s < NodePrefs::FAVOURITES_COUNT; s++) {
    char name[33];
    ContactInfo c;
    bool used = contactctl::favName(_prefs, s, name, sizeof(name), &c);
    bool chan = favslots::kind(_prefs, s) == NodePrefs::FAV_KIND_CHANNEL;
    lv_obj_t* b = lv_button_create(grid);
    lv_obj_set_size(b, w, homeTileH(2));   // two rows fill the page, as the apps
    lv_obj_set_style_pad_all(b, 4, 0);
    lv_obj_set_style_radius(b, theme::RADIUS, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(used ? theme::SURFACE : theme::BG), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE_2), LV_STATE_PRESSED);
    if (keysUi()) lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);   // as the apps
    if (!used && !keysUi()) {
      lv_obj_set_style_border_color(b, lv_color_hex(theme::SURFACE_2), 0);
      lv_obj_set_style_border_width(b, 1, 0);
    }
    lv_obj_add_event_cb(b, onFavTap, LV_EVENT_CLICKED, (void*)(uintptr_t)s);
    lv_obj_add_event_cb(b, onFavHold, LV_EVENT_LONG_PRESSED, (void*)(uintptr_t)s);
    const char* icon = !used ? LV_SYMBOL_PLUS : chan ? "#" : c.type == ADV_TYPE_ROOM ? LV_SYMBOL_HOME : UI_SYMBOL_USERS;
    tileFace(b, w, icon, used ? theme::ACCENT : theme::TEXT_MUTED, used ? name : TR("Add"), used ? theme::TEXT : theme::TEXT_MUTED);
    if (used) {
      int unread = chan ? _core->history.chUnread(_prefs->favourite_contacts[s][0])
                        : (c.type == ADV_TYPE_CHAT ? _core->dmUnread(c.id.pub_key) : 0);
      tileBadge(b, unread);
    }
  }
}

// A slot changed: the card redrawn if it's up.
void UITask::favRefresh() {
  if (_screen == SCR_HOME && home::s_page == home::FAVS) setHomePage(home::FAVS);
}

void UITask::favTap(int slot) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  char name[33];
  ContactInfo c;
  if (!contactctl::favName(_prefs, slot, name, sizeof(name), &c)) { favPickPopup(slot); return; }
  if (favslots::kind(_prefs, slot) == NodePrefs::FAV_KIND_CHANNEL) openChannel(_prefs->favourite_contacts[slot][0]);
  else if (c.type == ADV_TYPE_ROOM) openRoom(c.id.pub_key);
  else openDM(c.id.pub_key);
}

void UITask::favHold(int slot) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  char name[33];
  if (!contactctl::favName(_prefs, slot, name, sizeof(name))) { favPickPopup(slot); return; }
  devview::s_fav_slot = slot;
  lv_obj_t* panel = navPopupPanel(name, false);
  lv_obj_t* acts = buttonBar(panel);
  barButton(acts, i18n::Join(LV_SYMBOL_EDIT " ", TR("Change")), onFavAction, devview::F_CHANGE, false);
  barButton(acts, i18n::Join(LV_SYMBOL_TRASH " ", TR("Remove")), onFavAction, devview::F_REMOVE, false);
}

void UITask::favAction(uint8_t act) {
  int slot = devview::s_fav_slot;
  if (act == devview::F_CHANGE) { favPickPopup(slot); return; }
  favslots::clear(_prefs, slot);
  prefsSave();
  navClosePopup();
  favRefresh();
}

// A picker's contacts, favourites first with their star; `rooms`: rooms too.
// A row's user data is `base` + its number, its key s_pick_keys[number].
// `selected` (a key's prefix) stands out. The rows are real objects, so not
// without end: past PICK_MAX a line says so.
static void pickContacts(lv_obj_t* list, bool rooms, lv_event_cb_t cb, int base, const uint8_t* selected = nullptr) {
  using namespace devview;
  int rows = 0, total = the_mesh.getNumContacts();
  bool more = false;
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < total && !more; i++) {
      ContactInfo c;
      if (!the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c)) continue;
      if (c.type != ADV_TYPE_CHAT && !(rooms && c.type == ADV_TYPE_ROOM)) continue;
      if (contactctl::favourite(c) != (pass == 0)) continue;
      if (rows >= PICK_MAX) { more = true; break; }
      memcpy(s_pick_keys[rows], c.id.pub_key, PUB_KEY_SIZE);
      char t[48];
      textfit::fmt(t, sizeof(t), "%s%s%s", contactctl::favourite(c) ? UI_SYMBOL_STAR " " : "", c.name,
               c.type == ADV_TYPE_ROOM ? TR("  (room)") : "");
      lv_obj_t* row = listRow(list, t, NULL, cb, (void*)(uintptr_t)(base + rows));
      if (selected && memcmp(c.id.pub_key, selected, NodePrefs::FAVOURITE_PREFIX_LEN) == 0) styleSelected(row, true);
      rows++;
    }
  }
  if (more) {
    char t[96];
    textfit::fmt(t, sizeof(t), TR("Only the first %d are shown: favourites come first"), PICK_MAX);
    noteLabel(list, t);
  }
}

// What to put in a slot: channels, then contacts and rooms (favourites first).
void UITask::favPickPopup(int slot) {
  using namespace devview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  s_fav_slot = slot;
  char title[24];
  textfit::fmt(title, sizeof(title), TR("Slot %d"), slot + 1);
  lv_obj_t* panel = navPopupPanel(title, true);
  lv_obj_t* list = lv_obj_create(panel);
  styleSurface(list, theme::BG);
  lv_obj_set_width(list, LV_PCT(100));
  lv_obj_set_flex_grow(list, 1);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, theme::GAP, 0);
  sectionTitle(list, TR("CHANNELS"));
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    ChannelDetails ch;
    if (!the_mesh.getChannel(i, ch) || !ch.name[0]) continue;
    listRow(list, ch.name, NULL, onFavPick, (void*)(uintptr_t)i);
  }
  sectionTitle(list, TR("CONTACTS AND ROOMS"));
  pickContacts(list, true, onFavPick, PICK_CONTACT);
}

void UITask::favPick(int code) {
  using namespace devview;
  if (code >= PICK_CONTACT) favslots::pinContact(_prefs, s_fav_slot, s_pick_keys[code - PICK_CONTACT]);
  else favslots::pinChannel(_prefs, s_fav_slot, (uint8_t)code);
  prefsSave();
  navClosePopup();
  favRefresh();
}

// "Pin" in an options popup: six slot buttons with who is in them now.
void UITask::pinPopup(bool channel, uint8_t ch_idx, const uint8_t* pub_key) {
  using namespace devview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  s_pin_channel = channel;
  s_pin_ch = ch_idx;
  if (pub_key) memcpy(s_pin_key, pub_key, PUB_KEY_SIZE);
  lv_obj_t* panel = navPopupPanel(TR("Pin to favourites"), false);
  lv_obj_t* grid = lv_obj_create(panel);
  styleSurface(grid, theme::BG);
  lv_obj_set_scrollable(grid, false);
  lv_obj_set_size(grid, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_column(grid, theme::GAP, 0);
  lv_obj_set_style_pad_row(grid, theme::GAP, 0);
  int here = channel ? favslots::findChannel(_prefs, ch_idx) : favslots::findContact(_prefs, pub_key);
  for (int s = 0; s < NodePrefs::FAVOURITES_COUNT; s++) {
    char name[33], t[48];
    bool used = contactctl::favName(_prefs, s, name, sizeof(name));
    textfit::fmt(t, sizeof(t), "%d  %s", s + 1, used ? name : TR("empty"));
    lv_obj_t* b = lv_button_create(grid);
    lv_obj_set_size(b, 90, 36);
    lv_obj_set_style_pad_hor(b, 4, 0);
    lv_obj_set_style_radius(b, theme::RADIUS, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE), 0);
    lv_obj_add_event_cb(b, onPinSlot, LV_EVENT_CLICKED, (void*)(uintptr_t)s);
    lv_obj_t* l = label(b, t, THEME_FONT_SMALL, used ? theme::TEXT : theme::TEXT_MUTED);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(l, 82, lv_font_get_line_height(THEME_FONT_SMALL));   // one line, cut
    lv_obj_center(l);
    if (s == here) styleSelected(b, true);
  }
  label(panel, here >= 0 ? TR("Press its slot again to unpin.") : TR("A taken slot is replaced."), THEME_FONT_SMALL, theme::TEXT_MUTED);
}

void UITask::pinTo(int slot) {
  using namespace devview;
  int here = s_pin_channel ? favslots::findChannel(_prefs, s_pin_ch) : favslots::findContact(_prefs, s_pin_key);
  char msg[32];
  if (here == slot) {
    favslots::clear(_prefs, slot);
    textfit::copy(msg, sizeof(msg), TR("Unpinned"));
  } else {
    if (s_pin_channel) favslots::pinChannel(_prefs, slot, s_pin_ch);
    else favslots::pinContact(_prefs, slot, s_pin_key);
    textfit::fmt(msg, sizeof(msg), TR("Pinned to slot %d"), slot + 1);
  }
  prefsSave();
  navClosePopup();
  showToast(msg, 1500);
}
