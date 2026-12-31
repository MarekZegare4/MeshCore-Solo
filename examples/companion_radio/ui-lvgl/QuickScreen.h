// Quick messages and placeholders (the compose bar's "+", Settings > Messages
// & contacts > Quick messages), the advert popup (the quick panel's Advert), Settings > Bluetooth, and
// Messages' "Read all". The text side is ui-core/MessageText.h.
// Included by UITask.cpp (single translation unit).

namespace qview {

static const int PH_MAX = 12;
static const char* s_ph[PH_MAX];   // placeholders on offer (static strings)
static int s_ph_n = 0;
static int s_edit = -1;            // quick message being edited

static void collect() {
  s_ph_n = 0;
  msgtext::placeholders(&sensors, board.getMCUTemperature(), [](const char* ph, void*) { if (s_ph_n < PH_MAX) s_ph[s_ph_n++] = ph; }, nullptr);
}

// The placeholders as small buttons; `cb` gets the index as user data.
static lv_obj_t* chips(lv_obj_t* parent, lv_event_cb_t cb, bool wrap) {
  lv_obj_t* row = lv_obj_create(parent);
  styleSurface(row, theme::BG);
  lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, wrap ? LV_FLEX_FLOW_ROW_WRAP : LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, 4, 0);
  lv_obj_set_style_pad_row(row, 4, 0);
  if (wrap) lv_obj_set_scrollable(row, false);
  else { lv_obj_set_scroll_dir(row, LV_DIR_HOR); lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF); }
  for (int i = 0; i < s_ph_n; i++) {
    lv_obj_t* b = lv_button_create(row);
    lv_obj_set_size(b, LV_SIZE_CONTENT, 28);
    lv_obj_set_style_pad_hor(b, 8, 0);
    lv_obj_set_style_pad_ver(b, 0, 0);
    lv_obj_set_style_radius(b, theme::RADIUS, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE_2), 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
    lv_obj_center(label(b, s_ph[i], THEME_FONT_SMALL, theme::TEXT));
  }
  return row;
}

static void onQuickSend(lv_event_t* e)    { s_ui->quickSend((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onQuickInsert(lv_event_t* e)  { s_ui->quickInsert((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onQuickSlot(lv_event_t* e)    { s_ui->quickEdit((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onQuickEditPh(lv_event_t* e)  { s_ui->quickEditInsert((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onQuickEditKb(lv_event_t* e)  { s_ui->quickEditDone(lv_event_get_code(e) == LV_EVENT_READY); }
static void onQuickList(lv_event_t* e)    { (void)e; s_ui->showQuickMsgs(); }
static void onAdvertGo(lv_event_t* e)     { s_ui->advertSend((uintptr_t)lv_event_get_user_data(e) != 0); }
static void bluetoothHint(char* sub, size_t n) {
  if (!s_ui->isBluetoothEnabled()) textfit::copy(sub, n, TR("Off"));
  else if (s_ui->hasConnection()) textfit::copy(sub, n, TR("App connected"));
#if FEAT_KID_MODE
  else if (s_ui->kidModeActive() && the_mesh.getBLEPin()) textfit::copy(sub, n, TR("Locked"));
#endif
  else if (the_mesh.getBLEPin()) textfit::fmt(sub, n, TR("PIN %06lu"), (unsigned long)the_mesh.getBLEPin());
  else textfit::copy(sub, n, TR("Waiting for the app"));
}
static void onBtSwitch(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  lv_obj_t* sw = (lv_obj_t*)lv_event_get_target(e);
  s_ui->setBluetooth(lv_obj_has_state(sw, LV_STATE_CHECKED));
  char sub[48];
  bluetoothHint(sub, sizeof(sub));
  rowHintSet(lv_obj_get_parent(sw), sub);
}

}  // namespace qview

static void onOpenQuickMsgs(lv_event_t* e) { (void)e; s_ui->showQuickMsgs(); }

// ── The compose bar's "+" ─────────────────────────────────────────────────────

void UITask::quickPopup() {
  using namespace qview;
  if (!_compose_ta) return;
  collect();
  lv_obj_t* panel = navPopupPanel(TR("Quick"), true);
  lv_obj_set_scrollable(panel, true);
  label(panel, TR("Insert, filled in when sent:"), THEME_FONT_SMALL, theme::TEXT_MUTED);
  chips(panel, onQuickInsert, true);
  label(panel, TR("Send now:"), THEME_FONT_SMALL, theme::TEXT_MUTED);
  int shown = 0;
  for (int i = 0; i < msgtext::QUICK_COUNT; i++) {
    const char* t = msgtext::quick(_prefs, i);
    if (!t[0]) continue;
    char sent[MSG_TEXT_BUF];
    msgtext::expand(t, sent, sizeof(sent), _prefs);
    listRow(panel, t, strcmp(sent, t) ? sent : NULL, onQuickSend, (void*)(uintptr_t)i);   // what goes out
    shown++;
  }
  if (!shown) label(panel, TR("No quick messages yet."), THEME_FONT_SMALL, theme::TEXT_MUTED);
#if FEAT_KID_MODE
  if (!kidModeActive())
#endif
  listRow(panel, i18n::Join(LV_SYMBOL_EDIT "  ", TR("Edit quick messages")), NULL, onQuickList, NULL);
}

void UITask::quickSend(int slot) {
  const char* t = msgtext::quick(_prefs, slot);
  if (!t[0]) return;
  char text[MSG_TEXT_BUF];
  msgtext::expand(t, text, sizeof(text), _prefs);
  navClosePopup();
  if (sendThreadText(text)) refreshThread();
}

void UITask::quickInsert(int ph) {
  using namespace qview;
  if (ph < 0 || ph >= s_ph_n || !_compose_ta) return;
  navClosePopup();
  lv_textarea_add_text(_compose_ta, s_ph[ph]);   // the byte cap still applies (onComposeInsert)
  setKeyboardVisible(true);
}

// ── Settings > Messages & contacts > Quick messages ───────────────────────────

void UITask::showQuickMsgs() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  navClosePopup();
  _quick_from_thread = _screen == SCR_THREAD;
  _screen = SCR_QUICK;
  buildQuickMsgs();
}

void UITask::buildQuickMsgs() {
  using namespace qview;
  lv_obj_t* body = newScreen(TR("Quick messages"), true);
  lv_obj_t* g = group(body, nullptr);
  for (int i = 0; i < msgtext::QUICK_COUNT; i++) {
    const char* q = msgtext::quick(_prefs, i);
    char title[msgtext::QUICK_LEN + 8];
    textfit::fmt(title, sizeof(title), "%d   %s", i + 1, q[0] ? q : TR("(empty)"));
    lv_obj_t* row = listRow(g, title, NULL, onQuickSlot, (void*)(uintptr_t)i);
    if (!q[0]) lv_obj_set_style_text_color(rowTitle(row), lv_color_hex(theme::TEXT_MUTED), 0);
  }
  groupNote(body, TR("Sent from a chat's \"+\"; placeholders are filled in."));
}

// A field and the placeholders over the keyboard (a titled popup doesn't fit
// above 124 px of keys); the field's placeholder says which slot it is.
void UITask::quickEdit(int slot) {
  using namespace qview;
  if (!_prefs || slot < 0 || slot >= msgtext::QUICK_COUNT) return;
  collect();
  s_edit = slot;
  char ph[40];
  textfit::fmt(ph, sizeof(ph), TR("Quick message %d (empty clears it)"), slot + 1);
  TextEntry t = { "", onQuickEditKb };
  t.hint = ph;
  t.text = msgtext::quick(_prefs, slot);
  t.max_bytes = msgtext::QUICK_LEN - 1;
  t.words = true;
  t.bare = true;
  lv_obj_t* overlay = navTextEntry(t);
  if (keysUi()) { for (int i = 0; i < s_ph_n; i++) kb::padWord(_nav_ta, s_ph[i]); return; }
  lv_obj_t* row = chips(overlay, onQuickEditPh, false);
  lv_obj_set_width(row, lv_display_get_horizontal_resolution(NULL) - 16);
  lv_obj_set_pos(row, 8, theme::STATUS_H + 4 + 34 + 6);
}

void UITask::quickEditInsert(int ph) {
  using namespace qview;
  if (ph >= 0 && ph < s_ph_n && _nav_ta) lv_textarea_add_text(_nav_ta, s_ph[ph]);
}

void UITask::quickEditDone(bool ok) {
  using namespace qview;
  if (ok && _nav_ta && _prefs && s_edit >= 0) {
    msgtext::setQuick(_prefs, s_edit, lv_textarea_get_text(_nav_ta));
    prefsSave();
    showToast(msgtext::quick(_prefs, s_edit)[0] ? TR("Quick message saved") : TR("Quick message cleared"), 1200);
  }
  navClosePopup();
  if (ok && _screen == SCR_QUICK) {
    lv_obj_t* body = _body;
    int32_t y = body ? lv_obj_get_scroll_y(body) : 0;
    buildQuickMsgs();
    if (_body) { layoutNow(_body); lv_obj_scroll_to_y(_body, y, LV_ANIM_OFF); }
  }
}

// ── Advert (the quick panel) ─────────────────────────────────────────────────
// Shows you (and your position, if shared) to other nodes: now, or on a timer
// (the schema's PG_ADVERT page, ui-new's Tools > Auto-Advert).

void UITask::advertPopup() {
  using namespace qview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  lv_obj_t* panel = navPopupPanel(TR("Advert"), true);
  lv_obj_t* list = lv_obj_create(panel);
  styleSurface(list, theme::BG);
  lv_obj_set_width(list, LV_PCT(100));
  lv_obj_set_flex_grow(list, 1);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, theme::GAP, 0);
  lv_obj_t* g = group(list, TR("SEND NOW"));
  listRow(g, TR("Zero hop"), TR("Only nodes in range"), onAdvertGo, (void*)(uintptr_t)0);
  listRow(g, TR("Flood"), TR("Across the mesh"), onAdvertGo, (void*)(uintptr_t)1);
  schemaRows(list, settings::PG_ADVERT);
}

void UITask::advertSend(bool flood) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  navClosePopup();
  bool ok = flood ? the_mesh.advertFlood() : the_mesh.advert();
  if (ok) notify(UIEventType::ack);
  showToast(!ok ? TR("Advert failed") : flood ? TR("Flood advert sent") : TR("Zero-hop advert sent"));
}

// ── Settings > Bluetooth ──────────────────────────────────────────────────────
// BLE only: the USB link to a computer stays on. Not kept over a reboot
// (Bluetooth starts on, as on L1). As WiFi and GPS: the switch turns it on /
// off, the row opens its details -- here the pairing PIN.

static void bluetoothRow(lv_obj_t* body) {
  char sub[48];
  qview::bluetoothHint(sub, sizeof(sub));
  lv_obj_t* sw = switchRow(body, i18n::Join(LV_SYMBOL_BLUETOOTH "  ", TR("Bluetooth")), sub, s_ui->isBluetoothEnabled(), qview::onBtSwitch);
#ifdef BLE_PIN_CODE
  switchRowOpens(sw, onBlePin);
#else
  (void)sw;
#endif
}

void UITask::setBluetooth(bool on) {
  if (on) enableBluetooth(); else disableBluetooth();
  if (!on) showToast(TR("Bluetooth off - USB still works"), 1500);
  refreshStatusBar();
}

// ── Messages > Read all ───────────────────────────────────────────────────────

void UITask::markAllRead() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _core->markAllRead();
  showToast(TR("All marked read"), 1200);
  if (_screen == SCR_CHATS) refreshChats();
}
