#pragma once
// What see-through and clipped things cost a frame (-D UI_PERF_TEST -D
// PERF_LAYERS): each drawn as it is and drawn plain, and the frames of the
// motions they take part in. Over and over, 15 s apart; lines start "PERF".
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after the screens.

#if defined(UI_PERF_TEST) && defined(PERF_LAYERS) && defined(ESP32)
// The same thing drawn as it is and drawn plain, `area` redrawn alone: what its
// layer or blending costs a frame, apart from sending it to the panel.
struct PerfCost { float draw, copy, wait; };   // ms a frame: LVGL, the picture put together, the panel
template <class F>
static PerfCost perfRender(lv_obj_t* area, F set) {
  const int N = 10;
  set();
  lv_refr_now(NULL);
  lv_refr_now(NULL);
  const uint32_t w0 = lvport::s_flush_us, c0 = lvport::s_copy_us, t0 = micros();
  for (int i = 0; i < N; i++) { lv_obj_invalidate(area); lv_refr_now(NULL); }
  const uint32_t t = micros() - t0, w = lvport::s_flush_us - w0, c = lvport::s_copy_us - c0;
  return { (t - w - c) / 1000.0f / N, c / 1000.0f / N, w / 1000.0f / N };
}
template <class A, class B>
static void perfAb(const char* what, lv_obj_t* area, A as_is, B plain) {
  layoutNow(lv_screen_active());
  const PerfCost a = perfRender(area, as_is), b = perfRender(area, plain);
  Serial.printf("PERF layer %-16s %3ldx%-3ld draw %5.1f, plain %5.1f ms | copy %4.1f | wait %4.1f, %4.1f\n", what,
                (long)lv_obj_get_width(area), (long)lv_obj_get_height(area), a.draw, b.draw, a.copy, a.wait, b.wait);
}
static void perfMoved(const char* what) {   // what was just started, to its end
  PerfFrames f;
  const uint32_t w0 = lvport::s_flush_us, c0 = lvport::s_copy_us;
  perfSettle(f, 60);
  const float n = f.n ? f.n * 1000.0f : 1;
  Serial.printf("PERF moved %-16s frames %2lu avg %5.1f ms (copy %4.1f, wait %4.1f) max %5.1f ms\n", what, (unsigned long)f.n,
                f.sum / n, (lvport::s_copy_us - c0) / n, (lvport::s_flush_us - w0) / n, f.max / 1000.0f);
}
void UITask::perfLayers() {
  auto opa = [](lv_obj_t* o, lv_opa_t v) { return [o, v]() { lv_obj_set_style_opa(o, v, 0); }; };
  auto bg = [](lv_obj_t* o, lv_opa_t v) { return [o, v]() { lv_obj_set_style_bg_opa(o, v, 0); }; };
  auto clip = [](lv_obj_t* o, bool v) { return [o, v]() { lv_obj_set_style_clip_corner(o, v, 0); }; };
  PerfFrames idle;
  showHome();
  setHomePage(home::CLOCK); perfMoved("page to clock");
  setHomePage(home::MAP);   perfMoved("page to map");
  perfSettle(idle, 3000, 3000);   // its tiles
  if (lv_obj_t* a = home::mini::s_area) { auto nop = []() {}; perfAb("minimap", a, nop, nop); }
  setHomePage(home::APPS);  perfMoved("page to apps");
  if (lv_obj_t* b = home::s_page_box) perfAb("page sliding", b, opa(b, LV_OPA_70), opa(b, LV_OPA_COVER));
  {
    static lv_obj_t* ov = nullptr;
    lv_obj_t* p = popupOpen(lv_layer_top(), POP_FIT, ov);
    for (int i = 0; i < 6; i++) label(p, TR("A popup row"), THEME_FONT_BODY, theme::TEXT);
    perfMoved("popup in");
    lv_obj_delete(ov);
    lv_refr_now(NULL);
  }
  powerMenu(); perfMoved("power menu in");
  if (lv_obj_t* m = powermenu::s_menu) perfAb("power menu", m, bg(m, LV_OPA_90), bg(m, LV_OPA_COVER));
  powerMenuClose(); perfSettle(idle, 100);
  showSchemaSettings(1); fillFlush(); perfMoved("settings in");
  {
    struct Found { lv_obj_t *choice, *card; } at = { nullptr, nullptr };
    lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* u) {
      Found& at = *(Found*)u;
      if (!at.card && isGroup(o)) at.card = o;
      if (at.card && !at.choice && lv_obj_check_type(o, &lv_obj_class) && lv_obj_get_user_flag(o, FLAG_CHOICE) && choiceOf(o)) at.choice = o;
      return at.choice ? LV_OBJ_TREE_WALK_END : LV_OBJ_TREE_WALK_NEXT;
    }, &at);
    lv_obj_t *choice = at.choice, *card = at.card;
    if (choice) perfAb("choice held", choice, opa(choice, LV_OPA_60), opa(choice, LV_OPA_COVER));
    if (card) perfAb("card clipped", card, clip(card, true), clip(card, false));
  }
  {
    uint32_t t = micros(), worst = 0;
    showStorage();
    t = micros() - t;
    perfMoved("storage in");
    const uint32_t t0 = millis();
    int passes = 0;
    while (fillPending() && millis() - t0 < 2000) {   // the rest, as the loop would
      const uint32_t u = micros();
      fillTick();
      lv_timer_handler();
      const uint32_t d = micros() - u;
      if (d > worst) worst = d;
      passes++;
    }
    Serial.printf("PERF storage built in %.1f ms, the rest in %d passes, the longest %.1f ms\n", t / 1000.0f, passes, worst / 1000.0f);
  }
  perfSettle(idle, 500, 500);
  if (lv_obj_t* b = storeview::s_sd_bar) perfAb("storage bar", b, clip(b, true), clip(b, false));
  openMap(true); perfMoved("map in");
  perfSettle(idle, 5000, 5000);
  mapWheel(true);
  if (lv_obj_t* w = mapkeys::s_wheel) { auto nop = []() {}; perfAb("map wheel", w, nop, nop); }
  mapWheel(false);
  goHome(); perfMoved("side key home");
  setHomePage(home::APPS); perfSettle(idle, 300);
  { lv_obj_t* scr = lv_screen_active(); auto nop = []() {}; perfAb("whole Home", scr, nop, nop); }
  Serial.println("PERF layers done");
}
#endif
