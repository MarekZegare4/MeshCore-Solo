#pragma once
// What the receiver hears, on the lock screen (DeviceScreen.h): the station
// and what it says of itself, the channel somebody is on, how high the balloon
// is and where it comes down, who flies nearest. Only to be looked at: the
// keys there do nothing but unlock. With a PIN, one line over the keypad.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before DeviceScreen.h.

namespace lockcard {

struct Now {
  const char* icon;
  char main[48], sub[112];
  bool live, alarm;       // the second line: something is going on; somebody needs help
};

static lv_obj_t *s_card = nullptr, *s_icon = nullptr, *s_main = nullptr, *s_sub = nullptr, *s_mute = nullptr;

static void gone(lv_event_t* e) {
  if (lv_event_get_target_obj(e) == s_card) s_card = s_icon = s_main = s_sub = s_mute = nullptr;
}

// A text longer than its line (what a station sends), a line of whole words at a
// time: the `turn`th of them.
static const char* piece(char* t, int32_t w, uint32_t turn) {
  static const int MAX = 6;
  char* at[MAX];
  int n = 0;
  if (w <= 0) return t;
  for (char* p = t; *p && n < MAX;) {
    at[n++] = p;
    char* end = p;    // of the last word that fits
    for (char* q = p;; q++) {
      if (*q && *q != ' ') continue;
      const char was = *q;
      *q = '\0';
      lv_point_t sz;
      lv_text_get_size(&sz, p, THEME_FONT_SMALL, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
      *q = was;
      if (sz.x > w && end > p) break;
      end = q;
      if (!was) break;
    }
    p = end;
    while (*p == ' ') *p++ = '\0';
  }
  return n ? at[turn % n] : t;
}

static bool up() { return s_card && !lv_obj_is_hidden(s_card); }

// Out of sight till there is something to say (UITask::lockCardShow()).
static void make(lv_obj_t* parent, bool line) {
#if HAS_SDR
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_clickable(c, false);
  lv_obj_set_scrollable(c, false);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(c, line ? 6 : 10, 0);
  s_icon = label(c, "", line ? THEME_FONT_SMALL : THEME_FONT_TILE, theme::ACCENT);
  if (line) {
    lv_obj_set_size(c, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    s_main = label(c, "", THEME_FONT_SMALL, theme::TEXT);
    s_sub = nullptr;
  } else {
    lv_obj_set_size(c, lv_display_get_horizontal_resolution(NULL) - 2 * theme::PAD, LV_SIZE_CONTENT);
    styleSurface(c, theme::SURFACE);
    lv_obj_set_style_radius(c, theme::RADIUS, 0);
    lv_obj_set_style_pad_hor(c, 10, 0);
    lv_obj_set_style_pad_ver(c, 5, 0);
    lv_obj_t* col = lv_obj_create(c);
    lv_obj_remove_style_all(col);
    lv_obj_set_clickable(col, false);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_height(col, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    s_main = label(col, "", THEME_FONT_BODY, theme::TEXT);
    s_sub = label(col, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
    for (lv_obj_t* l : { s_main, s_sub }) {
      lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
      lv_obj_set_width(l, LV_PCT(100));
    }
    lv_obj_set_height(s_main, lv_font_get_line_height(THEME_FONT_BODY));
  }
  s_mute = label(c, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_card = c;
  lv_obj_add_event_cb(c, gone, LV_EVENT_DELETE, NULL);
  lv_obj_set_hidden(c, true);
#endif
}

}  // namespace lockcard

#if HAS_SDR
bool UITask::lockCardNow(void* out) {
  using namespace lockcard;
  Now& w = *(Now*)out;
  w = { "", "", "", false, false };
  if (!tuner::on()) return false;
  const bool imp = _prefs && _prefs->units_imperial;
  const uint32_t now = millis();
  char a[32], b[24];
  int32_t me[2];
  const bool placed = sondeFrom(me[0], me[1]);
  auto way = [&](int32_t lat, int32_t lon) {   // "3.4 km  SW", or nothing
    a[0] = '\0';
    if (!placed) return a;
    geo::fmtDist(b, sizeof(b), geo::haversineKm(me[0], me[1], lat, lon), imp, true);
    snprintf(a, sizeof(a), "%s %s", b, geo::bearingCardinal(geo::bearingDeg(me[0], me[1], lat, lon)));
    return a;
  };
  const bool failed = tuner::s_rx.state() == sdr::FAILED;

  if (_screen == SCR_FM) {
    using namespace fmview;
    w.icon = LV_SYMBOL_AUDIO;
    char name[9] = "", text[65] = "";
    if (!s_scanning) tuner::s_rx.rds(name, text);
    trimmed(name);
    trimmed(text);
    const sdr::Station* st = tuner::stationAt(s_hz);
    textfit::fmt(w.main, sizeof(w.main), "%u.%u%s%s", (unsigned)(s_hz / 1000000), (unsigned)(s_hz / 100000 % 10), name[0] || (st && st->name[0]) ? "  " : " MHz",
                 name[0] ? name : st ? st->name : "");
    if (s_scanning) textfit::copy(w.sub, sizeof(w.sub), TR("Looking for stations"));
    else if (text[0]) textfit::copy(w.sub, sizeof(w.sub), text);
    else textfit::fmt(w.sub, sizeof(w.sub), "%s %d dB", TR("Signal"), (int)(tuner::s_rx.snr() + 0.5f));
  } else if (_screen == SCR_SPECTRUM) {
    using namespace specview;
    if (SPANS[s_span]) return false;   // a picture, which is not here to be seen
    static const char* const MODE[] = { "FM", "NFM", "AM" };
    w.icon = UI_SYMBOL_AREA;
    snprintf(w.main, sizeof(w.main), "%s MHz  %s", fmtMhz(a, sizeof(a), s_hz, 3), MODE[s_mode]);
    textfit::fmt(w.sub, sizeof(w.sub), "%s %d dB", TR("Signal"), (int)(tuner::s_rx.snr() + 0.5f));
  } else if (_screen == SCR_SCAN) {
    using namespace scanview;
    w.icon = UI_SYMBOL_DISH;
    w.live = s_scan.heard();
    const uint32_t hz = w.live || s_hand ? s_scan.hz() : s_hit_n ? s_hit[0].hz : 0;
    if (!hz) {
      const auto& d = s_scan.band();
      snprintf(w.main, sizeof(w.main), "%s-%s MHz", tuner::fmtMhz(a, sizeof(a), d.lo, -1), tuner::fmtMhz(b, sizeof(b), d.hi, -1));
      textfit::copy(w.sub, sizeof(w.sub), TR("Nobody so far"));
    } else {
      channel(b, sizeof(b), hz);
      textfit::fmt(w.main, sizeof(w.main), "%s%s%s", tuner::fmtMhz(a, sizeof(a), hz, 3), b[0] ? "  " : " MHz", b);
      if (w.live) textfit::copy(w.sub, sizeof(w.sub), TR("Somebody talks"));
      else if (s_hand) textfit::copy(w.sub, sizeof(w.sub), TR("Listening"));
      else {
        const uint32_t quiet = now - s_hit[0].ms;
        chart::ago(quiet / 60000, b, sizeof(b));
        textfit::fmt(w.sub, sizeof(w.sub), TR("Last heard: %s"), quiet < 60000 ? TR("under a minute ago") : b);
      }
    }
  } else if (_screen == SCR_SONDE || sondeview::s_map) {
    using namespace sondeview;
    w.icon = UI_SYMBOL_CHUTE;
    const Heard* h = shown();
    if (!h) { textfit::copy(w.main, sizeof(w.main), TR("Weather balloons")); textfit::copy(w.sub, sizeof(w.sub), TR("Looking for balloons")); }
    else if (!h->placed) textfit::copy(w.main, sizeof(w.main), h->last.fix.serial);
    else {
      const sdr::Rs41Fix& x = h->last.fix;
      if (sondeview::down(*h) && fabsf(x.up) < 1) textfit::fmt(w.main, sizeof(w.main), "%s  %s", x.serial, TR("On the ground"));
      else {
        geo::fmtHeight(b, sizeof(b), (int)x.alt, imp);
        if (imp) snprintf(w.main, sizeof(w.main), "%s  %s %d ft/min", b, x.up < 0 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, abs((int)lroundf(x.up * 196.85f)));
        else snprintf(w.main, sizeof(w.main), "%s  %s %.1f m/s", b, x.up < 0 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, fabsf(x.up));
      }
      if (h->land) {
        const int32_t left = (int32_t)(h->land_ms - now);
        const uint32_t utc = rtc_clock.getCurrentTime() + left / 1000;
        struct tm ti;
        char at[24];
        if (_core->localNow(ti) && localTm(utc, tzMinAt(_prefs, utc), ti)) fmtClock(at, sizeof(at), ti, _prefs, true);
        else snprintf(at, sizeof(at), "%d min", left > 0 ? (int)(left / 60000) : 0);
        way((int32_t)lround(h->land_lat * 1e6), (int32_t)lround(h->land_lon * 1e6));
        const int k = textfit::fmt(w.sub, sizeof(w.sub), TR("Lands about %s"), at);
        if (a[0]) snprintf(w.sub + k, sizeof(w.sub) - k, ", %s", a);
      } else textfit::copy(w.sub, sizeof(w.sub), way((int32_t)lround(x.lat * 1e6), (int32_t)lround(x.lon * 1e6)));
    }
  } else if (_screen == SCR_AIR || airview::s_map) {
    using namespace airview;
    w.icon = UI_SYMBOL_PLANE;
    uint8_t order[air::Table::MAX];
    const int n = sorted(order, placed ? me : nullptr, nullptr);
    const air::Craft* c = n ? &s_t.at(order[0]) : nullptr;
    for (int i = 0; i < n; i++) if (s_t.at(order[i]).is.trouble > (c ? c->is.trouble : 0) && s_t.at(order[i]).is.trouble >= air::MEDICAL) c = &s_t.at(order[i]);   // who needs help before who is near
    if (!c) { textfit::copy(w.main, sizeof(w.main), TR("Air traffic")); textfit::copy(w.sub, sizeof(w.sub), TR("Nobody so far")); }
    else {
      const air::Report& r = c->is;
      nameOf(*c, b, sizeof(b));
      float mine;
      char high[24] = "";
      if (r.kind == air::STATION) { if (!isnan(r.wind)) snprintf(high, sizeof(high), imp ? "%.0f mph" : "%.0f km/h", r.wind * (imp ? 2.236936f : 3.6f)); }
      else if (r.alt != air::NO_ALT) {
        if (_core->course.currentAltitude(mine)) {
          const int d = (int)lroundf((r.alt - mine) * (imp ? 3.28084f : 1));
          snprintf(high, sizeof(high), "%s%d %s", d < 0 ? "\xE2\x88\x92" : "+", abs(d), imp ? "ft" : "m");
        } else geo::fmtHeight(high, sizeof(high), r.alt, imp);
      }
      textfit::fmt(w.main, sizeof(w.main), "%s%s%s", b, high[0] ? "  " : "", high);
      w.alarm = r.trouble >= air::MEDICAL;
      way(r.lat, r.lon);
      int k = textfit::fmt(w.sub, sizeof(w.sub), "%s%s%s", r.trouble == air::DISTRESS ? TR("Calls for help") : r.trouble == air::MEDICAL ? TR("Needs a doctor") : kindName(r.kind), a[0] ? ", " : "", a);
      if (n > 1 && !w.alarm) textfit::fmt(w.sub + k, sizeof(w.sub) - k, "  +%d", n - 1);
    }
  } else if (_screen == SCR_USB_RX) {
    w.icon = LV_SYMBOL_USB;
    snprintf(w.main, sizeof(w.main), "%s MHz", tuner::fmtMhz(a, sizeof(a), tuner::s_cfg.hz, 3));
    textfit::copy(w.sub, sizeof(w.sub), TR("SDR over USB"));
  } else return false;
  if (failed) textfit::copy(w.sub, sizeof(w.sub), TR("The receiver doesn't answer"));
  return true;
}
#endif

// With the lock screen's other readings, once a second.
void UITask::lockCardShow() {
#if HAS_SDR
  using namespace lockcard;
  if (!s_card) return;
  Now w;
  const bool on = lockCardNow(&w);
  if (lv_obj_is_hidden(s_card) == on) lv_obj_set_hidden(s_card, !on);
  if (!on) return;
  setText(s_icon, s_sub ? w.icon : UI_SYMBOL_PHONES);   // a small one: the app's own
  setText(s_main, w.main);
  setTextColor(s_icon, w.alarm ? theme::FAIL : theme::ACCENT);
  if (s_sub) {
    const int32_t line = w.sub[0] ? lv_font_get_line_height(THEME_FONT_SMALL) : 0;
    if (lv_obj_get_style_height(s_sub, LV_PART_MAIN) != line) lv_obj_set_height(s_sub, line);
    setText(s_sub, piece(w.sub, lv_obj_get_content_width(s_sub), millis() / 4000));
    setTextColor(s_sub, w.alarm ? theme::FAIL : w.live ? theme::ACCENT : theme::TEXT_MUTED);
  } else if (w.alarm) setTextColor(s_main, theme::FAIL);
  const bool sound = _screen == SCR_FM || _screen == SCR_SPECTRUM || _screen == SCR_SCAN;
  setText(s_mute, sound && (tuner::s_muted || !tuner::s_vol) ? UI_SYMBOL_MUTE : "");
#endif
}
