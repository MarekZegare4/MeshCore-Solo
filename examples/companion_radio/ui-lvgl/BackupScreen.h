#pragma once
// Settings > Backup: the whole device to the SD card and back, in the
// configurator's own file (ui-core/BackupFile.h, MyMeshBackup.h), so a backup
// made here opens in the configurator and tools/solo/config.py, and theirs here.
//
// Save: a password (optional) and Save. With a password the file is sealed
// and also holds the identity key and the WiFi passwords. Files go to /backup
// on the card, named by the local time and the node's name; of those, the 5
// newest are kept (a file put there by hand is never removed).
// Restore: a file of /backup tapped -- a sealed one opens with the password
// typed above -- then which parts go back (as the configurator: all but the
// identity key and the name / PIN / time zone, unless switched on), Restore
// twice, and a restart offered when done.
//
// Save and restore hold the loop (the "Please wait" popup, LongTask.h); a
// password's key takes a few seconds (PBKDF2, 310000 rounds, as the site's).
//
// Single-TU fragment: included at the end of ui-lvgl/UITask.cpp.

#include "SdRoot.h"
#include "../TextFit.h"
#include "../ui-core/BackupFile.h"
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#ifdef ESP32
#include <esp_random.h>
#endif

namespace bkview {

static const char* const DIR_PATH = SD_ROOT "/backup";
static const int KEEP = 5;            // the device's own backups kept
static const int FILES_MAX = 24;
static const size_t FILE_MAX = 4u << 20;   // a backup bigger than this isn't one of ours
static const int PW_CHARS = 100;      // a password's, held to by the fields: a longer one cut
static const size_t PW_BUF = PW_CHARS * 4 + 1;   // without a word would seal with another. In UTF-8

static lv_obj_t* s_pass = nullptr;     // the password field
static lv_obj_t* s_kb = nullptr;
static lv_obj_t* s_status = nullptr;
static lv_obj_t* s_overlay = nullptr;  // the restore popup, then the result's
static lv_obj_t* s_go_lbl = nullptr;   // its Restore button's label (tap twice)
static lv_obj_t* s_open_pw = nullptr;  // an encrypted file's own password, in a popup of its own
static int s_asking = -1;              // the file it is asked for

static PSRAM_BSS char s_files[FILES_MAX][64];   // names in DIR_PATH, newest first
static int s_files_n = 0;

static bkfile::Buf s_text;            // the file being restored, opened
static char* s_inner = nullptr;
static size_t s_inner_len = 0;
static bkfile::Header s_head;
static uint32_t s_parts = 0;          // what goes back
static int s_open = -1;               // its index in s_files

// The device's own files: "YYYY-MM-DD_HHMM_<name>.json".
static bool ours(const char* n) {
  for (int i = 0; i < 15; i++) {
    const char c = n[i];
    if (i == 4 || i == 7) { if (c != '-') return false; }
    else if (i == 10 || i == 15) { if (c != '_') return false; }
    else if (c < '0' || c > '9') return false;
  }
  return n[15] == '_';
}

static int newestFirst(const void* a, const void* b) { return -strcmp((const char*)a, (const char*)b); }

static void scan() {
  s_files_n = 0;
  DIR* d = opendir(DIR_PATH);
  if (!d) return;
  while (struct dirent* de = readdir(d)) {
    const size_t l = strlen(de->d_name);
    if (l < 6 || de->d_name[0] == '.' || strcasecmp(de->d_name + l - 5, ".json") != 0 || l >= sizeof(s_files[0])) continue;
    keepNewest(s_files, s_files_n, FILES_MAX, de->d_name);
  }
  closedir(d);
  qsort(s_files, s_files_n, sizeof(s_files[0]), newestFirst);
}

// After a save: the device's own beyond the newest KEEP go.
static void prune() {
  scan();
  int kept = 0;
  for (int i = 0; i < s_files_n; i++) {
    if (!ours(s_files[i]) || ++kept <= KEEP) continue;
    char p[96];
    snprintf(p, sizeof(p), "%s/%s", DIR_PATH, s_files[i]);
    remove(p);
  }
  scan();
}

static void fillRandom(uint8_t* out, size_t n) {
#ifdef ESP32
  esp_fill_random(out, n);
#else
  for (size_t i = 0; i < n; i++) out[i] = (uint8_t)rand();
#endif
}

static void step(uint32_t done, uint32_t of) { longtask::progress(done, of); }

struct FileSink {
  FILE* f;
  bool ok = true;
  static void put(void* ctx, const char* s, size_t n) {
    FileSink* k = (FileSink*)ctx;
    if (k->ok && fwrite(s, 1, n, k->f) != n) k->ok = false;
  }
};

static void dropOpened() {
  if (s_inner && s_inner_len) memset(s_inner, 0, s_inner_len);   // a sealed one's text held the key
  s_text.release();
  s_inner = nullptr;
  s_inner_len = 0;
  s_open = -1;
}

// "2026-12-21T14:30:05.000Z" -> "2026-12-21 15:30", the local time (UTC if
// the time zone isn't known); as it came if it isn't that.
static void savedText(const NodePrefs* p, const char* iso, char* out, size_t n) {
  int y, mo, d, h, mi;
  if (sscanf(iso, "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi) != 5) { snprintf(out, n, "%s", iso); return; }
  // Days since 1970 (H. Hinnant's days_from_civil).
  const int yy = y - (mo <= 2);
  const int era = (yy >= 0 ? yy : yy - 399) / 400;
  const unsigned yoe = (unsigned)(yy - era * 400);
  const unsigned doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long days = era * 146097L + (long)(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468L;
  struct tm t;
  if (days > 0 && localTime(p, t, (uint32_t)(days * 86400L + h * 3600L + mi * 60L)))
    snprintf(out, n, "%04d-%02d-%02d %02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
  else
    snprintf(out, n, "%04d-%02d-%02d %02d:%02d UTC", y, mo, d, h, mi);
}

// Each part's row in the restore popup.

}  // namespace bkview

static void onBackupField(lv_event_t* e) { (void)e; s_ui->backupEdit(); }
static void onBackupKb(lv_event_t* e) { (void)e; s_ui->backupKeyboardHide(); }
static void onBackupSave(lv_event_t* e) { (void)e; s_ui->backupSave(); }
static void onBackupFile(lv_event_t* e) { s_ui->backupOpen((int)(intptr_t)lv_event_get_user_data(e)); }
static void onBackupPart(lv_event_t* e) {
  const int p = (int)(intptr_t)lv_event_get_user_data(e);
  if (lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED)) bkview::s_parts |= 1u << p;
  else bkview::s_parts &= ~(1u << p);
}
static void onBackupPwKb(lv_event_t* e) { s_ui->backupPasswordDone(lv_event_get_code(e) == LV_EVENT_READY); }
static void onBackupTap(lv_event_t* e) { s_ui->backupTap((int)(intptr_t)lv_event_get_user_data(e)); }
static void onOpenBackup(lv_event_t* e) { (void)e; s_ui->showBackup(); }

void UITask::showBackup() {
  _screen = SCR_BACKUP;
  buildBackup();
}

void UITask::buildBackup() {
  using namespace bkview;
  s_pass = s_kb = s_status = s_overlay = s_go_lbl = s_open_pw = nullptr;   // went with the old screen
  s_asking = -1;
  dropOpened();
  lv_obj_t* body = newScreen(TR("Backup"), true);
  if (!lvport::mountStorage()) {
    groupText(groupLine(group(body, nullptr), false), TR("No SD card."), TR("Put one in to save a backup on it."), theme::TEXT_MUTED);
    return;
  }

  sectionTitle(body, TR("SAVE TO THE SD CARD"));
  s_pass = textField(body, TR("Password to encrypt it (optional)"));
  lv_textarea_set_password_mode(s_pass, true);
  lv_textarea_set_max_length(s_pass, PW_CHARS);
  lv_obj_add_event_cb(s_pass, onBackupField, LV_EVENT_CLICKED, NULL);
  primaryButton(body, i18n::Join(LV_SYMBOL_SAVE "  ", TR("Save backup")), onBackupSave);
  s_status = label(body, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_label_set_long_mode(s_status, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s_status, LV_PCT(100));
  lv_obj_set_hidden(s_status, true);   // until there is something to say
  groupNote(body, TR("With a password the file is encrypted, and only then holds the identity key, the WiFi "
                     "and the room passwords. Without one, it holds none of them."));

  scan();
  lv_obj_t* g = group(body, TR("ON THE CARD"));
  for (int i = 0; i < s_files_n; i++) {
    char p[96], sub[32];
    struct stat st;
    snprintf(p, sizeof(p), "%s/%s", DIR_PATH, s_files[i]);
    snprintf(sub, sizeof(sub), "%ld KB", stat(p, &st) == 0 ? (long)(st.st_size + 1023) / 1024 : 0L);
    listRow(g, s_files[i], sub, onBackupFile, (void*)(intptr_t)i);
  }
  if (!s_files_n) groupText(groupLine(g, false), TR("None yet"), nullptr, theme::TEXT_MUTED);
  groupNote(body, TR("In /backup on the card; the 5 newest saved here are kept. The configurator's backups "
                     "put there show here too, and these open in it."));

  s_kb = kb::create(screen(), _prefs);
  lv_obj_set_size(s_kb, LV_PCT(100), kb::height());
  lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_add_event_cb(s_kb, onBackupKb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(s_kb, onBackupKb, LV_EVENT_CANCEL, NULL);
  lv_obj_set_hidden(s_kb, true);
}

void UITask::backupEdit() {
  using namespace bkview;
  if (!s_kb || !s_pass) return;
  lv_keyboard_set_textarea(s_kb, s_pass);
  fieldFocus(s_pass, true);
  if (lv_obj_is_hidden(s_kb)) {
    lv_obj_set_hidden(s_kb, false);
    if (_body) lv_obj_set_height(_body, lv_obj_get_height(_body) - lv_obj_get_height(s_kb));
  }
  layoutNow(screen());
  lv_obj_scroll_to_view(s_pass, LV_ANIM_OFF);
}

void UITask::backupKeyboardHide() {
  using namespace bkview;
  if (!s_kb || lv_obj_is_hidden(s_kb)) return;
  lv_obj_set_hidden(s_kb, true);
  fieldFocus(s_pass, false);
  if (_body) lv_obj_set_height(_body, lv_obj_get_height(_body) + lv_obj_get_height(s_kb));
}

namespace bkview {

// The device to a new file in DIR_PATH (sealed when pw isn't empty); its
// name into name. False: the card couldn't take it (nothing left half-written).
static bool saveFile(const NodePrefs* prefs, const char* pw, char* name, size_t name_n, bkfile::Report& rep) {
  mkdir(SD_ROOT, 0777);   // the sim's MEMFS may not have it yet (the card: fails, harmless)
  mkdir(DIR_PATH, 0777);
  // The name: local time, then the node's name in safe letters.
  struct tm t;
  if (!localTime(prefs, t)) { const time_t now = (time_t)rtc_clock.getCurrentTime(); gmtime_r(&now, &t); }
  char who[24];
  size_t o = 0;
  for (const char* c = prefs ? prefs->node_name : ""; *c && o < sizeof(who) - 1; c++)
    who[o++] = (isalnum((unsigned char)*c) || *c == '-') ? *c : '_';
  who[o] = '\0';
  char path[96], tmp[96];
  textfit::fmt(name, name_n, "%04d-%02d-%02d_%02d%02d_%s.json", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
           t.tm_hour, t.tm_min, o ? who : "device");
  snprintf(path, sizeof(path), "%s/%s", DIR_PATH, name);
  struct stat st;
  for (int n = 2; stat(path, &st) == 0 && n < 10; n++) {   // two in one minute
    snprintf(name, name_n, "%04d-%02d-%02d_%02d%02d_%s_%d.json", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
             t.tm_hour, t.tm_min, o ? who : "device", n);
    snprintf(path, sizeof(path), "%s/%s", DIR_PATH, name);
  }
  snprintf(tmp, sizeof(tmp), "%s/.saving.tmp", DIR_PATH);

  bool ok = false;
  longtask::Job job(1000);
  bkfile::Buf inner;
  jsonw::Writer w(bkfile::Buf::put, &inner);
  {
    longtask::Part part(0, pw[0] ? 300 : 900, 1000);
    ok = the_mesh.backupWrite(w, pw[0] != 0, rep);
  }
  FILE* f = ok && !inner.failed ? fopen(tmp, "w") : nullptr;
  ok = false;
  if (f) {
    FileSink sink{ f };
    bkfile::Outer out;
    char saved[32];
    const time_t now = (time_t)rtc_clock.getCurrentTime();
    struct tm u;
    gmtime_r(&now, &u);
    snprintf(saved, sizeof(saved), "%04d-%02d-%02dT%02d:%02d:%02d.000Z", u.tm_year + 1900, u.tm_mon + 1, u.tm_mday,
             u.tm_hour, u.tm_min, u.tm_sec);
    out.saved = saved;
    out.board = board.getManufacturerName();
    out.firmware = FIRMWARE_VERSION;
    out.name = prefs ? prefs->node_name : "";
    {
      longtask::Part part(pw[0] ? 300 : 900, 1000, 1000);
      longtask::say(pw[0] ? TRN("Encrypting") : TRN("Writing to the card"));
      ok = bkfile::seal(inner, pw, out, FileSink::put, &sink, fillRandom, step);
    }
    ok = ok && sink.ok && fflush(f) == 0;
    if (ok) fsync(fileno(f));   // on the card before it counts as saved
    ok = fclose(f) == 0 && ok;
  }
  if (inner.p) memset(inner.p, 0, inner.n);   // the sealed text, or the plain one
  if (ok) ok = rename(tmp, path) == 0;
  if (!ok) remove(tmp);
  if (ok) prune();
  return ok;
}

// A file of DIR_PATH read and opened (sealed: with pw) into s_text / s_inner.
// READ_FAIL: not there, or too big. Anything but OK leaves nothing held.
static const uint8_t READ_FAIL = 0xFF;
static uint8_t openFile(const char* file, const char* pw) {
  dropOpened();
  char p[96];
  snprintf(p, sizeof(p), "%s/%s", DIR_PATH, file);
  FILE* f = fopen(p, "r");
  struct stat st;
  if (!f || fstat(fileno(f), &st) != 0 || st.st_size <= 0 || (size_t)st.st_size > FILE_MAX || !s_text.reserve(st.st_size + 1)) {
    if (f) fclose(f);
    return READ_FAIL;
  }
  s_text.n = fread(s_text.p, 1, st.st_size, f);
  s_text.p[s_text.n] = '\0';
  fclose(f);
  uint8_t r = bkfile::peek(s_text.p, s_text.n, s_head);
  if (r == bkfile::NOT_BACKUP || (r == bkfile::NEED_PASSWORD && !pw[0])) { dropOpened(); return r; }
  {
    longtask::Job job(1000);
    longtask::say(s_head.encrypted ? TRN("Decrypting") : TRN("Reading the card"));
    r = bkfile::open(s_text.p, s_text.n, pw, s_inner, s_inner_len, step);
  }
  if (r != bkfile::OK) { dropOpened(); return r; }
  const jsonr::Value d = jsonr::parse(s_inner, s_inner_len);
  s_head.parts = bkfile::partsOf(d);
  if (!s_head.name[0]) d["identity"]["name"].str(s_head.name, sizeof(s_head.name));
  return bkfile::OK;
}

}  // namespace bkview

void UITask::backupSave() {
  using namespace bkview;
  backupKeyboardHide();
  if (!lvport::mountStorage()) { showToast(TR("No SD card.")); return; }
  char pw[PW_BUF], name[64];
  textfit::copy(pw, sizeof(pw), s_pass ? lv_textarea_get_text(s_pass) : "");
  bkfile::Report rep;
  const bool ok = saveFile(_prefs, pw, name, sizeof(name), rep);
  memset(pw, 0, sizeof(pw));
  if (!ok) { showToast(TR("Couldn't write the backup to the card."), 3000); return; }
  char msg[256];
  int at = textfit::fmt(msg, sizeof(msg), TR("Saved %s%s.\nContacts: %d, channels: %d, routes: %d."), name,
                    rep.key ? TR(", encrypted, with the identity key") : "", rep.contacts, rep.channels, rep.routes);
  for (int i = 0; i < rep.n_notes && at < (int)sizeof(msg) - 8; i++)
    at += textfit::fmt(msg + at, sizeof(msg) - at, i ? "; %s" : TR("\nLeft out: %s"), rep.notes[i]);
  // Rebuilt for the new file in the list; the message under the button.
  showBackup();
  if (s_status) { lv_label_set_text(s_status, msg); lv_obj_set_hidden(s_status, false); }
  showToast(TR("Backup saved"));
}

// A file tapped: a plain one opened at once; an encrypted one asks for its
// own password first (a popup of its own -- not the field above, which is the
// password a new backup is saved with).
void UITask::backupOpen(int idx) {
  using namespace bkview;
  if (idx < 0 || idx >= s_files_n || s_overlay) return;
  backupKeyboardHide();
  backupOpenWith(idx, "");
}

void UITask::backupAskPassword(int idx, bool wrong) {
  using namespace bkview;
  if (s_overlay) return;
  s_asking = idx;
  lv_obj_t* panel = popupOpen(screen(), POP_TOP, s_overlay);
  lv_obj_set_style_pad_row(panel, 6, 0);
  aboveLetters(panel);
  if (!keysUi()) label(panel, TR("This backup is encrypted"), THEME_FONT_BODY, theme::TEXT);
  noteLabel(panel, wrong ? TR("Wrong password. Try again:") : TR("Its password, to open it:"));
  s_open_pw = textField(panel);
  lv_textarea_set_password_mode(s_open_pw, true);
  lv_textarea_set_max_length(s_open_pw, PW_CHARS);
  lv_obj_add_state(s_open_pw, LV_STATE_FOCUSED);
  lv_obj_t* kbd = kb::create(s_overlay, _prefs);
  lv_obj_set_size(kbd, LV_PCT(100), kb::height());
  lv_obj_align(kbd, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(kbd, s_open_pw);
  lv_obj_add_event_cb(kbd, onBackupPwKb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(kbd, onBackupPwKb, LV_EVENT_CANCEL, NULL);
}

// The password popup's keyboard: Enter opens the file with it, Cancel closes.
void UITask::backupPasswordDone(bool ok) {
  using namespace bkview;
  const int idx = s_asking;
  char pw[PW_BUF] = "";
  if (s_open_pw) {
    textfit::copy(pw, sizeof(pw), lv_textarea_get_text(s_open_pw));
    lv_textarea_set_text(s_open_pw, "");
  }
  if (s_overlay) lvport::deleteLater(s_overlay);   // its own keyboard is still in the event that got here
  s_overlay = s_open_pw = nullptr;
  s_asking = -1;
  if (ok && idx >= 0) backupOpenWith(idx, pw);
  memset(pw, 0, sizeof(pw));
}

// Read and opened (an encrypted one with pw), then the parts to put back.
void UITask::backupOpenWith(int idx, const char* pw) {
  using namespace bkview;
  if (idx < 0 || idx >= s_files_n) return;
  const uint8_t r = openFile(s_files[idx], pw);
  switch (r) {
    case bkfile::OK: break;
    case READ_FAIL:              showToast(TR("Can't read that file."), 3000); return;
    case bkfile::NOT_BACKUP:     showToast(TR("Not a Solo backup."), 3000); return;
    case bkfile::NEED_PASSWORD:  backupAskPassword(idx, pw[0] != 0); return;
    case bkfile::WRONG_PASSWORD: backupAskPassword(idx, true); return;
    default:                     showToast(TR("The file is damaged."), 3500); return;
  }
  s_open = idx;
  const jsonr::Value d = jsonr::parse(s_inner, s_inner_len);
  s_parts = s_head.parts & bkfile::DEFAULT_PARTS;

  lv_obj_t* panel = popupOpen(screen(), POP_FULL, s_overlay);
  lv_obj_set_style_pad_row(panel, 6, 0);
  label(panel, TR("Restore from this backup?"), THEME_FONT_TITLE, theme::TEXT);
  char line[96], when[32];
  savedText(_prefs, s_head.saved, when, sizeof(when));
  textfit::fmt(line, sizeof(line), "%s  -  %s", s_head.name[0] ? s_head.name : TR("a device"), when);
  noteLabel(panel, line);
  lv_obj_t* list = scrollList(panel);
  lv_obj_set_flex_grow(list, 1);
  lv_obj_t* g = group(list, nullptr);
  for (int i = 0; i < bkfile::P_COUNT; i++) {
    if (!(s_head.parts & (1u << i))) continue;
    const jsonr::Value v = d[bkfile::PART_KEY[i]];
    char sub[48] = "";
    if (i == bkfile::P_KEY) textfit::copy(sub, sizeof(sub), TR("This node becomes the one backed up"));
    else if (i == bkfile::P_IDENTITY) textfit::copy(sub, sizeof(sub), TR("Also the position and Bluetooth name"));
    else if (v.isArray()) textfit::fmt(sub, sizeof(sub), (i == bkfile::P_CONTACTS || i == bkfile::P_WAYPOINTS || i == bkfile::P_ROUTES)
                                   ? TR("%d, added to those here") : "%d", v.size());
    switchRow(g, i18n::tr(bkfile::PART_LABEL[i]), sub[0] ? sub : nullptr, (s_parts >> i) & 1, onBackupPart, (void*)(intptr_t)i);
  }
  lv_obj_t* row = flexBox(panel, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(row, LV_PCT(100));
  lv_obj_set_style_pad_column(row, theme::GAP, 0);
  auto button = [&](const char* text, uint32_t bg, int act) {
    lv_obj_t* b = lv_button_create(row);
    lv_obj_set_height(b, 38);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_radius(b, theme::RADIUS, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_add_event_cb(b, onBackupTap, LV_EVENT_CLICKED, (void*)(intptr_t)act);
    lv_obj_t* l = label(b, text, THEME_FONT_BODY, theme::TEXT);
    lv_obj_center(l);
    return l;
  };
  button(TR("Cancel"), theme::SURFACE_2, 0);
  s_go_lbl = button(TR("Restore"), theme::FAIL, 1);
}

// The popups' buttons: 0 Cancel / Close, 1 Restore (twice), 2 Restart.
void UITask::backupTap(int act) {
  using namespace bkview;
  if (act == 2) { restartScreen(TR("The backup is restored.")); return; }
  if (act == 0 || !s_inner) {
    if (s_overlay) lvport::deleteLater(s_overlay);
    s_overlay = s_go_lbl = s_open_pw = nullptr;
    s_asking = -1;
    dropOpened();
    return;
  }
  if (!s_parts) { showToast(TR("Switch on what to put back.")); return; }
  if (!tapConfirmed(s_go_lbl, TR("Press again"))) return;
  if (s_go_lbl) lv_label_set_text(s_go_lbl, TR("Restoring..."));
  lv_refr_now(NULL);
  bkfile::Report rep;
  the_mesh.backupRestore(jsonr::parse(s_inner, s_inner_len), s_parts, rep);
  dropOpened();
  if (s_overlay) { lv_obj_delete(s_overlay); s_overlay = s_go_lbl = nullptr; }

  lv_obj_t* panel = popupOpen(screen(), POP_FIT, s_overlay);
  lv_obj_set_style_pad_row(panel, 8, 0);
  label(panel, rep.bad ? TR("Restored, not all of it") : TR("Restored"), THEME_FONT_TITLE, theme::TEXT);
  char msg[600];
  int at = textfit::fmt(msg, sizeof(msg), rep.bad ? TR("%d put back, %d not:") : TR("%d put back."), rep.ok, rep.bad);
  for (int i = 0; i < rep.n_notes && at < (int)sizeof(msg) - 4; i++) at += textfit::fmt(msg + at, sizeof(msg) - at, "\n%s", rep.notes[i]);
  noteLabel(panel, msg);
  noteLabel(panel, TR("Restart now, so that everything put back takes effect."));
  lv_obj_t* row = flexBox(panel, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(row, LV_PCT(100));
  lv_obj_set_style_pad_column(row, theme::GAP, 0);
  for (int k = 0; k < 2; k++) {
    lv_obj_t* b = lv_button_create(row);
    lv_obj_set_height(b, 38);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_radius(b, theme::RADIUS, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(k ? theme::ACCENT : theme::SURFACE_2), 0);
    lv_obj_add_event_cb(b, onBackupTap, LV_EVENT_CLICKED, (void*)(intptr_t)(k ? 2 : 0));
    lv_obj_t* l = label(b, k ? TR("Restart") : TR("Later"), THEME_FONT_BODY, k ? theme::ON_ACCENT : theme::TEXT);
    lv_obj_center(l);
  }
}

void UITask::backupBack() {
  using namespace bkview;
  if (s_overlay) backupTap(0);
  else if (s_kb && !lv_obj_is_hidden(s_kb)) backupKeyboardHide();
  else showSettings();
}

#ifdef SOLO_TEST_HOOKS
// tools/hwtest.py: "bksave [password]" -> "> <file>,<ms>,<contacts>,<settings>";
// "bkload <file> [password]" -> "> <put back>,<refused>,<ms>" (the default
// parts, as the screen's); "bkls" -> "> <file>,<file>..." newest first;
// "bkkdf <iterations> <salt> <password>" -> "> <key hex>,<ms>" (the KDF alone).
bool UITask::backupTestCommand(const char* cmd, char* reply, int n) {
  using namespace bkview;
  const bool save = !strncmp(cmd, "bksave", 6) && (!cmd[6] || cmd[6] == ' ');
  const bool load = !strncmp(cmd, "bkload ", 7);
  if (!strncmp(cmd, "bkkdf ", 6)) {   // "bkkdf <iterations> <salt> <password>" -> "> <key hex>, <ms>"
    char salt[32], pw[64];
    unsigned long it = 0;
    if (sscanf(cmd + 6, "%lu %31s %63s", &it, salt, pw) != 3) { snprintf(reply, n, "Error, bkkdf <iterations> <salt> <password>"); return true; }
    uint8_t key[bkcrypt::KEY_LEN];
    const uint32_t t0 = millis();
    {
      longtask::Job job(1000);   // the popup, and the watchdog fed
      longtask::say(TRN("Encrypting"));
      bkcrypt::deriveKey(pw, (const uint8_t*)salt, strlen(salt), (uint32_t)it, key, step);
    }
    int o = snprintf(reply, n, "> ");
    for (size_t i = 0; i < sizeof(key); i++) o += snprintf(reply + o, n - o, "%02x", key[i]);
    snprintf(reply + o, n - o, ",%lu", (unsigned long)(millis() - t0));
    return true;
  }
  if (!save && !load && strcmp(cmd, "bkls")) return false;
  if (!lvport::mountStorage()) { snprintf(reply, n, "Error, no SD card"); return true; }
  const uint32_t t0 = millis();
  if (save) {
    char name[64];
    bkfile::Report rep;
    if (!saveFile(_prefs, cmd[6] ? cmd + 7 : "", name, sizeof(name), rep)) { snprintf(reply, n, "Error, not written"); return true; }
    textfit::fmt(reply, n, "> %s,%lu,%d,%d", name, (unsigned long)(millis() - t0), rep.contacts, rep.settings);
    return true;
  }
  if (!load) {
    scan();
    int o = snprintf(reply, n, "> ");
    for (int i = 0; i < s_files_n && o < n - 2; i++) o += textfit::fmt(reply + o, n - o, "%s%s", i ? "," : "", s_files[i]);
    return true;
  }
  char file[64];
  const char* sp = strchr(cmd + 7, ' ');
  snprintf(file, sizeof(file), "%.*s", sp ? (int)(sp - cmd - 7) : (int)strlen(cmd + 7), cmd + 7);
  const uint8_t r = openFile(file, sp ? sp + 1 : "");
  if (r != bkfile::OK) { snprintf(reply, n, "Error, open %d", r); return true; }
  bkfile::Report rep;
  the_mesh.backupRestore(jsonr::parse(s_inner, s_inner_len), s_head.parts & bkfile::DEFAULT_PARTS, rep);
  dropOpened();
  snprintf(reply, n, "> %d,%d,%lu", rep.ok, rep.bad, (unsigned long)(millis() - t0));
  return true;
}
#endif
