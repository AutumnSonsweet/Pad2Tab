#include <cmath>

#include "core/config.h"
#include "core/hotkey_rules.h"
#include "core/i18n.h"
#include "core/key_merge.h"
#include "core/press_filter.h"
#include "core/rect_edit.h"
#include "core/stats.h"
#include "core/window_fit.h"
#include "test.h"

using namespace p2t;

TEST(hotkey_rules) {
  const uint32_t Z = 'Z', X = 'X', F9 = 0x78;
  CHECK(validateHotkey(kModCtrl | kModShift, F9, Z, X) == HotkeyError::None);
  CHECK(validateHotkey(0, 'A', Z, X) == HotkeyError::NeedsModifier);           // bare letter
  CHECK(validateHotkey(kModShift, 'A', Z, X) == HotkeyError::NeedsModifier);   // Shift+letter is typing
  CHECK(validateHotkey(kModCtrl, 0x11, Z, X) == HotkeyError::ModifierOnly);    // Ctrl alone
  CHECK(validateHotkey(kModCtrl, 0x7B, Z, X) == HotkeyError::Reserved);        // F12
  CHECK(validateHotkey(kModAlt, 0x09, Z, X) == HotkeyError::Reserved);         // Alt+Tab
  CHECK(validateHotkey(kModAlt, 0x73, Z, X) == HotkeyError::Reserved);         // Alt+F4
  CHECK(validateHotkey(kModCtrl | kModAlt, 0x2E, Z, X) == HotkeyError::Reserved);
  CHECK(validateHotkey(kModCtrl | kModShift, X, Z, X) == HotkeyError::SameAsHitKey);
  CHECK(validateHotkey(kModCtrl | kModShift, Z, Z, X) == HotkeyError::SameAsHitKey);
  CHECK(validateHotkey(kModCtrl, 0, Z, X) == HotkeyError::NoKey);
  CHECK(validateHitKey('X', F9, Z) == HitKeyError::None);
  CHECK(validateHitKey(0x10, F9, Z) == HitKeyError::ModifierOrSystem);
  CHECK(validateHitKey(0x1B, F9, Z) == HitKeyError::ModifierOrSystem);
  CHECK(validateHitKey(F9, F9, Z) == HitKeyError::SameAsHotkey);
  CHECK(validateHitKey(Z, F9, Z) == HitKeyError::SameAsOtherKey);
  // Keys that would act on the whole system on every tap.
  for (uint32_t bad : {0x03u, 0x05u, 0x06u, 0x5Bu, 0x5Fu, 0xADu, 0xB3u, 0xFFu})
    CHECK(validateHitKey(bad, F9, 0) == HitKeyError::ModifierOrSystem);
  for (uint32_t ok : {0x01u, 0x02u, 0x04u, 0x20u, 0xBAu})  // mouse buttons, Space, ';'
    CHECK(validateHitKey(ok, F9, 0) == HitKeyError::None);
  CHECK(formatHotkey(kModCtrl | kModShift, L"F9") == L"Ctrl+Shift+F9");
}

TEST(key_merge_physical_and_aux_overlap) {
  KeyMerge k;
  // Aux first, physical joins, aux leaves first, physical leaves.
  using D = KeyMerge::Down;
  CHECK(k.auxPress());                     // inject down
  CHECK(k.physicalDown() == D::Repress);   // still a real press for the game: up + down instead
  CHECK(k.physicalDown() == D::Pass);      // its auto-repeat passes
  CHECK(!k.auxRelease());                  // physical still holds: no up
  CHECK(k.physicalUp());                   // physical up passes: single up
  // Physical first, aux joins, physical leaves first, aux leaves.
  CHECK(k.physicalDown() == D::Pass);
  CHECK(!k.auxPress());                    // no extra down
  CHECK(k.physicalDown() == D::Pass);      // auto-repeat while both hold: no re-press
  CHECK(!k.physicalUp());                  // swallowed: aux still holds
  CHECK(k.auxRelease());                   // inject the single up
  // Auto-repeat while only physical holds passes through.
  CHECK(k.physicalDown() == D::Pass);
  CHECK(k.physicalDown() == D::Pass);
  CHECK(k.physicalUp());
  // Release without press is a no-op.
  CHECK(!k.auxRelease());
}

TEST(press_filter_counts_new_presses_but_modifiers) {
  PressFilter p;
  CHECK(p.down('Z'));
  CHECK(!p.down('Z'));  // auto-repeat while held
  CHECK(!p.down('Z'));
  p.up('Z');
  CHECK(p.down('Z'));  // pressed again
  CHECK(p.down('X'));  // another key while Z is held
  CHECK(p.down(0x20));  // Space, Esc and the like count too
  CHECK(!p.down(0x10) && !p.down(0xA0) && !p.down(0xA2) && !p.down(0xA4) && !p.down(0x5B));  // Shift Ctrl Alt Win
  p.up(0xA0);
  CHECK(!p.down(0xA0));  // a modifier never counts
  CHECK(!p.down(0x1FF));  // out of range
  p.reset();
  CHECK(p.down('X'));  // after reset a held key counts once more
}

TEST(config_round_trip) {
  AppConfig c;
  c.mode = Mode::Touch;
  c.aimSet = true;
  c.aim = NormRect{0.31, 0.1, 0.99, 0.9};
  c.screen.monitorPath = "\\\\?\\DISPLAY#TST0001#1&2345&0&UID1#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}";
  c.screen.monitorName = "\\\\.\\DISPLAY1";
  c.screen.rel = PixelRect{100, 50, 1600, 1200};
  c.screen.monitorWidth = 2880;
  c.screen.monitorHeight = 1920;
  c.devicePath = "\\\\?\\HID#TEST0001&Col02#1&2345abcd&0&0001#{4d1e55b2-f16f-11cf-88cb-001111000030}";
  c.hotkeyMods = kModCtrl | kModAlt;
  c.hotkeyVk = 'P';
  c.hitKeys[0] = 'A';
  c.hitKeys[1] = 'S';
  c.auxZone = false;
  c.aspectLock = true;
  c.blockGestures = kGestureScroll | kGestureFourFinger;
  c.targetProcess = "osu!.exe;osu!lazer.exe";
  const AppConfig d = parseConfig(serializeConfig(c));
  CHECK(d.mode == Mode::Touch);
  CHECK(d.aimSet);
  CHECK(std::fabs(d.aim.left - 0.31) < 1e-6 && std::fabs(d.aim.bottom - 0.9) < 1e-6);
  CHECK(d.screen.monitorPath == c.screen.monitorPath);
  CHECK(d.screen.monitorName == c.screen.monitorName);
  CHECK(d.screen.rel == c.screen.rel);
  CHECK_EQ(d.screen.monitorWidth, 2880);
  CHECK(d.devicePath == c.devicePath);
  CHECK_EQ(d.hotkeyMods, kModCtrl | kModAlt);
  CHECK_EQ(d.hotkeyVk, 'P');
  CHECK_EQ(d.hitKeys[0], 'A');
  CHECK_EQ(d.hitKeys[1], 'S');
  CHECK(!d.auxZone);
  CHECK(d.aspectLock);
  CHECK_EQ(d.blockGestures, kGestureScroll | kGestureFourFinger);
  CHECK_EQ(d.version, kConfigVersion);
  CHECK(d.targetProcess == c.targetProcess);
}

TEST(config_language_and_tr) {
  AppConfig c;
  CHECK(serializeConfig(c).find("language=") == std::string::npos);  // unset: follow the system
  c.language = "en";
  CHECK(parseConfig(serializeConfig(c)).language == "en");
  CHECK(parseConfig("language=zh\n").language == "zh");
  CHECK(parseConfig("language=fr\n").language.empty());
  CHECK(i18n::parse("", Lang::Zh) == Lang::Zh);
  CHECK(i18n::parse("en", Lang::Zh) == Lang::En);
  const Lang before = i18n::current();
  i18n::set(Lang::Zh);
  CHECK(std::wstring(tr(L"中", L"en")) == L"中");
  i18n::set(Lang::En);
  CHECK(std::wstring(tr(L"中", L"en")) == L"en");
  i18n::set(before);
}

TEST(config_defaults_and_malformed_input) {
  const AppConfig d = parseConfig("");
  CHECK(d.mode == Mode::AimOnly);
  CHECK(!d.aimSet);
  CHECK_EQ(d.hotkeyMods, kModCtrl | kModShift);
  CHECK_EQ(d.hotkeyVk, 0x78);
  CHECK_EQ(d.hitKeys[0], 0x01);  // left mouse button
  CHECK_EQ(d.hitKeys[1], 'X');
  CHECK(d.auxZone);
  CHECK(!d.aspectLock);
  CHECK_EQ(d.blockGestures, kGestureAll);
  CHECK(d.targetProcess == "osu!.exe");
  CHECK_EQ(parseConfig("gestures=255\n").blockGestures, kGestureAll);
  // Switched off, the switch remembers which groups to turn back on (never none).
  const AppConfig off = parseConfig("gestures=0\ngesturesWhenOn=4\n");
  CHECK_EQ(off.blockGestures, 0u);
  CHECK_EQ(off.gesturesWhenOn, kGestureThreeFinger);
  CHECK_EQ(parseConfig("gestures=0\ngesturesWhenOn=0\n").gesturesWhenOn, kGestureAll);
  CHECK_EQ(parseConfig("gestures=6\ngesturesWhenOn=1\n").gesturesWhenOn, 6u);  // on: what is blocked
  CHECK(parseConfig("mode=touch\n").mode == Mode::Touch);
  CHECK(parseConfig("mode=other\n").mode == Mode::AimOnly);  // unknown values fall back to the default
  // Equal hit keys are separated; Z is kept when chosen.
  const AppConfig same = parseConfig("hitKey1=88\nhitKey2=88\n");
  CHECK(same.hitKeys[0] != same.hitKeys[1]);
  const AppConfig zx = parseConfig("version=7\nhitKey1=90\nhitKey2=88\n");
  CHECK_EQ(zx.hitKeys[0], 'Z');
  CHECK_EQ(zx.hitKeys[1], 'X');
  CHECK_EQ(zx.version, kConfigVersion);
  const AppConfig one = parseConfig("hitKey1=1\nhitKey2=0\n");  // left click only
  CHECK_EQ(one.hitKeys[0], 1);
  CHECK_EQ(one.hitKeys[1], 0);
  CHECK(isMouseButtonVk(1) && isMouseButtonVk(2) && !isMouseButtonVk('Z'));
  const AppConfig e =parseConfig("\xEF\xBB\xBF[Pad2Tab]\nmode=touch\naim=1,2,x\nhotkeyVk=abc\nscreenRect=0,0,-5,10\n"
                                  "aim2=0.1\n garbage line\n");
  CHECK(e.mode == Mode::Touch);
  CHECK(!e.aimSet);
  CHECK_EQ(e.hotkeyVk, 0x78);
  CHECK(!e.screen.valid());
  const AppConfig f = parseConfig("aim=0.9,0.9,0.1,0.1\n");
  CHECK(f.aimSet && f.aim.left < f.aim.right && f.aim.top < f.aim.bottom);
  const AppConfig g = parseConfig("aim=0.5,0.5,0.5,0.5\n");
  CHECK(g.aim.width() >= 0.02 - 1e-9 && g.aim.height() >= 0.02 - 1e-9);
  // Hand-edited hit keys that would press Win or a media key fall back to the defaults.
  const AppConfig keys = parseConfig("hitKey1=91\nhitKey2=173\n");
  CHECK_EQ(keys.hitKeys[0], 0x01);
  CHECK_EQ(keys.hitKeys[1], 'X');
  // Out-of-range numbers are rejected instead of overflowing the pixel conversion.
  const AppConfig huge = parseConfig("screenRect=1e30,0,100,100\nscreenMonitorSize=1e300,10\naim=1e9,0,1,1\n");
  CHECK(!huge.screen.valid());
  CHECK_EQ(huge.screen.monitorWidth, 0);
  CHECK(!huge.aimSet);
}

TEST(rect_edit_hit_and_drag) {
  const RectD r{100, 100, 300, 200};
  CHECK(hitTest(r, 200, 150, 5) == Hit::Inside);
  CHECK(hitTest(r, 101, 101, 5) == Hit::TL);
  CHECK(hitTest(r, 299, 199, 5) == Hit::BR);
  CHECK(hitTest(r, 100, 150, 5) == Hit::L);
  CHECK(hitTest(r, 200, 203, 5) == Hit::B);
  CHECK(hitTest(r, 50, 50, 5) == Hit::None);

  const RectD bounds{0, 0, 1, 1};
  const RectD s{0.2, 0.2, 0.6, 0.6};
  // Move keeps size and stays inside.
  RectD m = applyDrag(Hit::Inside, s, 0.7, 0.0, bounds, 0.05, 0.05);
  CHECK(std::fabs(m.w() - 0.4) < 1e-9 && std::fabs(m.r - 1.0) < 1e-9);
  // Resize left edge past the right edge stops at the minimum size.
  RectD l = applyDrag(Hit::L, s, 0.9, 0.0, bounds, 0.05, 0.05);
  CHECK(std::fabs(l.w() - 0.05) < 1e-9 && l.r == s.r);
  // Corner resize clamps to bounds.
  RectD c = applyDrag(Hit::BR, s, 5, 5, bounds, 0.05, 0.05);
  CHECK(c.r == 1.0 && c.b == 1.0 && c.l == s.l && c.t == s.t);
  // Drag-to-create in any direction.
  RectD n = fromPoints(0.8, 0.9, 0.3, 0.1, bounds, 0.05, 0.05);
  CHECK(n == (RectD{0.3, 0.1, 0.8, 0.9}));
  RectD tiny = fromPoints(0.99, 0.5, 0.99, 0.5, bounds, 0.05, 0.05);
  CHECK(tiny.w() >= 0.05 - 1e-9 && tiny.r <= 1.0);
}

TEST(rect_edit_aspect_lock) {
  const RectD bounds{0, 0, 1, 1};
  const double A = 2.0;  // width / height
  auto aspectOf = [](const RectD& r) { return r.w() / r.h(); };
  auto inside = [&](const RectD& r) { return r.l >= -1e-9 && r.t >= -1e-9 && r.r <= 1 + 1e-9 && r.b <= 1 + 1e-9; };
  const RectD s{0.2, 0.2, 0.6, 0.4};  // 0.4 x 0.2, already 2:1
  // Corner: keeps the opposite corner and the aspect, follows the larger pull.
  RectD c = applyDragAspect(Hit::BR, s, 0.1, 0.0, bounds, 0.05, 0.05, A);
  CHECK(c.l == s.l && c.t == s.t && std::fabs(aspectOf(c) - A) < 1e-9 && std::fabs(c.w() - 0.5) < 1e-9);
  RectD c2 = applyDragAspect(Hit::TL, s, 0.0, -0.1, bounds, 0.05, 0.05, A);  // height pulled: 0.3 -> width 0.6
  CHECK(c2.r == s.r && c2.b == s.b && std::fabs(c2.w() - 0.6) < 1e-9 && std::fabs(aspectOf(c2) - A) < 1e-9);
  // Corner clamped by the bounds stays at the aspect.
  RectD c3 = applyDragAspect(Hit::BR, s, 5, 5, bounds, 0.05, 0.05, A);
  CHECK(inside(c3) && std::fabs(aspectOf(c3) - A) < 1e-9 && std::fabs(c3.r - 1.0) < 1e-9);
  // Edge: keeps the opposite edge and the centre line.
  RectD e = applyDragAspect(Hit::R, s, 0.2, 0, bounds, 0.05, 0.05, A);
  CHECK(e.l == s.l && std::fabs(e.w() - 0.6) < 1e-9 && std::fabs((e.t + e.b) / 2 - 0.3) < 1e-9);
  RectD eb = applyDragAspect(Hit::B, s, 0, 0.1, bounds, 0.05, 0.05, A);
  CHECK(eb.t == s.t && std::fabs(eb.h() - 0.3) < 1e-9 && std::fabs((eb.l + eb.r) / 2 - 0.4) < 1e-9);
  // Move is unconstrained; zero aspect falls back to the free drag.
  CHECK(applyDragAspect(Hit::Inside, s, 0.1, 0.1, bounds, 0.05, 0.05, A) == applyDrag(Hit::Inside, s, 0.1, 0.1, bounds, 0.05, 0.05));
  CHECK(applyDragAspect(Hit::R, s, 0.1, 0, bounds, 0.05, 0.05, 0) == applyDrag(Hit::R, s, 0.1, 0, bounds, 0.05, 0.05));
  // Create in any direction, also from a corner of the bounds.
  RectD n = fromPointsAspect(0.8, 0.9, 0.3, 0.6, bounds, 0.05, 0.05, A);
  CHECK(n.r == 0.8 && n.b == 0.9 && std::fabs(aspectOf(n) - A) < 1e-9 && std::fabs(n.w() - 0.6) < 1e-9);
  RectD tiny = fromPointsAspect(1.0, 1.0, 1.0, 1.0, bounds, 0.05, 0.05, A);
  CHECK(inside(tiny) && std::fabs(aspectOf(tiny) - A) < 1e-9 && tiny.w() >= 0.1 - 1e-9);
  // Reshape keeps centre and area, and fits into the bounds.
  RectD r = reshapeAspect(RectD{0.2, 0.2, 0.6, 0.6}, bounds, A);
  CHECK(std::fabs(aspectOf(r) - A) < 1e-9 && std::fabs(r.w() * r.h() - 0.16) < 1e-9);
  CHECK(std::fabs((r.l + r.r) / 2 - 0.4) < 1e-9 && std::fabs((r.t + r.b) / 2 - 0.4) < 1e-9);
  RectD big = reshapeAspect(RectD{0, 0, 1, 1}, bounds, A);
  CHECK(inside(big) && std::fabs(aspectOf(big) - A) < 1e-9 && std::fabs(big.w() - 1.0) < 1e-9);
}

TEST(percentiles_nearest_rank) {
  std::vector<uint32_t> v;
  for (uint32_t i = 1; i <= 100; ++i) v.push_back(i);
  const Percentiles p = percentiles(v);
  CHECK_EQ(p.n, 100);
  CHECK_EQ(p.p50, 50);
  CHECK_EQ(p.p95, 95);
  CHECK_EQ(p.p99, 99);
  CHECK_EQ(p.max, 100);
  std::vector<uint32_t> empty;
  CHECK_EQ(percentiles(empty).n, 0);
  SampleRing ring;
  for (uint32_t i = 0; i < SampleRing::kSize + 10; ++i) ring.add(i);
  CHECK_EQ(ring.copy().size(), SampleRing::kSize);
}

TEST(panel_fits_the_screen) {
  // Frame of a normal window (caption + resize borders), in DIPs.
  const double fw = 16, fh = 39;
  auto outerW = [&](const PanelFit& f) { return f.width * f.zoom + fw; };
  auto outerH = [&](const PanelFit& f) { return f.height * f.zoom + fh; };

  // 2880 x 1920 at 250% (work area 1152 x 720 DIPs): the panel at the system scale would cover
  // the whole screen, so the content shrinks a little and the window leaves room around it.
  PanelFit f = fitPanel(1152, 720, fw, fh);
  CHECK(f.zoom < 1 && f.zoom >= kPanelMinZoom);
  CHECK(f.width >= kPanelMinW && f.height >= kPanelMinH);
  CHECK(outerW(f) <= 0.9 * 1152 && outerH(f) <= 0.9 * 720);

  // The same screen at 200% (1440 x 912): the designed size fits as it is.
  f = fitPanel(1440, 912, fw, fh);
  CHECK(f.zoom == 1);
  CHECK(std::fabs(f.width - 1100) < 1e-9 && std::fabs(f.height - 680) < 1e-9);

  // 1440p at 100%: a larger window, capped and still panel-shaped.
  f = fitPanel(2560, 1392, fw, fh);
  CHECK(f.zoom == 1);
  CHECK(f.width > 1100 && f.width <= 1440 && f.height > 680 && f.height <= 900);
  CHECK(f.width / f.height >= 1.45 - 1e-9 && f.width / f.height <= 1.75 + 1e-9);

  // 1080p at 150% (1280 x 672): smaller content, never below the floor.
  f = fitPanel(1280, 672, fw, fh);
  CHECK(f.zoom < 1 && f.zoom >= kPanelMinZoom && outerH(f) <= 672);

  // Whatever the screen, the window stays inside the work area and the scale inside its range;
  // above the floor the layout keeps its minimum size.
  for (double w : {640.0, 800.0, 1024.0, 1093.0, 1280.0, 1366.0, 1536.0, 1920.0, 2560.0, 3840.0})
    for (double h : {400.0, 560.0, 672.0, 720.0, 816.0, 1032.0, 1392.0, 1872.0, 2112.0}) {
      const PanelFit g = fitPanel(w, h, fw, fh);
      CHECK(g.zoom >= kPanelMinZoom && g.zoom <= 1);
      CHECK(outerW(g) <= w + 1e-9 && outerH(g) <= h + 1e-9);
      if (g.zoom > kPanelMinZoom) CHECK(g.width >= kPanelMinW - 1e-9 && g.height >= kPanelMinH - 1e-9);
    }
}
