// Engine replay tests with constructed frames (both modes, aux strip on/off, two-hand edge cases).
#include <initializer_list>
#include <string>
#include <vector>

#include "core/engine.h"
#include "test.h"

using namespace p2t;

namespace {

const PadRange kPad{0, 1481, 0, 911};
// Aim box: right 70 % of the pad, full height -> aux strip is x < 444.3. Target 1000 x 1000 px.
const NormRect kAim{0.3, 0.0, 1.0, 1.0};
const PixelRect kScreen{0, 0, 1000, 1000};

ContactSample C(uint32_t id, int x, int y, bool tip = true, bool conf = true) {
  return ContactSample{id, tip, conf, x, y};
}

// Compact textual trace of a batch: "M@x,y" cursor move, "D0"/"U1" key 0 down / key 1 up.
std::string trace(const OutputBatch& b) {
  std::string s;
  for (uint32_t i = 0; i < b.opCount; ++i) {
    const Op& op = b.ops[i];
    if (!s.empty()) s += " ";
    switch (op.type) {
      case OpType::Move:
        s += "M@" + std::to_string(op.pt.x) + "," + std::to_string(op.pt.y);
        break;
      case OpType::KeyDown:
        s += "D" + std::to_string(op.key);
        break;
      case OpType::KeyUp:
        s += "U" + std::to_string(op.key);
        break;
    }
  }
  return s;
}

struct Fx {
  Engine e;
  OutputBatch b;
  explicit Fx(Mode m, NormRect aim = kAim, bool aux = true, PixelRect scr = kScreen) {
    e.configure(EngineConfig{m, makeMapper(kPad, aim, scr, aux)}, b);
    b.clear();
  }
  std::string step(std::initializer_list<ContactSample> cs, bool allowed = true, uint32_t busy = 0) {
    Frame f;
    for (const auto& c : cs) f.contacts[f.count++] = c;
    b.clear();
    e.process(f, allowed, b, busy);
    return trace(b);
  }
  std::string handBack() {  // a key pressed on the keyboard
    b.clear();
    e.handBack(b);
    return trace(b);
  }
  PixelPoint at(int x, int y) const { return mapClamped(e.config().mapper, x, y); }
  std::string M(int x, int y) const {
    const PixelPoint p = at(x, y);
    return "M@" + std::to_string(p.x) + "," + std::to_string(p.y);
  }
};

#define CHECK_TRACE(actual, expected)                                                                     \
  do {                                                                                                    \
    const std::string a__ = (actual), e__ = (expected);                                                   \
    if (a__ != e__) {                                                                                     \
      ++::t::failures;                                                                                    \
      std::printf("  FAIL %s:%d [%s]\n    got:  %s\n    want: %s\n", __FILE__, __LINE__, ::t::current,     \
                  a__.c_str(), e__.c_str());                                                              \
    }                                                                                                     \
  } while (0)

}  // namespace

// ---------------------------------------------------------------------------------------------
// AimOnly

TEST(aim_only_positions_on_land_and_never_presses) {
  Fx f(Mode::AimOnly, kAim, false);
  CHECK_TRACE(f.step({C(1, 800, 400)}), f.M(800, 400));
  CHECK_TRACE(f.step({C(1, 800, 400)}), "");  // unchanged: no redundant move
  CHECK_TRACE(f.step({C(1, 900, 500)}), f.M(900, 500));
  CHECK_TRACE(f.step({C(1, 900, 500, false)}), "");  // lift: cursor stays
  PixelPoint p;
  CHECK(f.e.cursor(p) && p == f.at(900, 500));
}

TEST(aim_only_second_finger_never_steals) {
  Fx f(Mode::AimOnly, kAim, false);
  f.step({C(1, 800, 400)});
  CHECK_TRACE(f.step({C(1, 800, 400), C(2, 1200, 100)}), "");
  CHECK_TRACE(f.step({C(1, 810, 400), C(2, 1300, 100)}), f.M(810, 400));
  // Cursor finger lifts; the finger that landed meanwhile stays ignored.
  CHECK_TRACE(f.step({C(1, 810, 400, false), C(2, 1300, 120)}), "");
  CHECK_TRACE(f.step({C(2, 1310, 130)}), "");
  CHECK_TRACE(f.step({C(2, 1310, 130, false)}), "");
  // A fresh finger drives the cursor again.
  CHECK_TRACE(f.step({C(3, 600, 600)}), f.M(600, 600));
}

TEST(aim_only_clamps_outside_box) {
  Fx f(Mode::AimOnly, kAim, false);
  // Without the aux strip the left area is just outside the box: clamped to its left edge.
  CHECK_TRACE(f.step({C(1, 10, 455)}), "M@0," + std::to_string(f.at(10, 455).y));
}

TEST(aim_only_aux_strip_hits_at_cursor_second_key_for_overlap) {
  Fx f(Mode::AimOnly);
  CHECK_TRACE(f.step({C(1, 800, 400)}), f.M(800, 400));  // right hand only aims
  CHECK_TRACE(f.step({C(1, 800, 400), C(2, 100, 500)}), "D0");
  CHECK_TRACE(f.step({C(1, 800, 400), C(2, 100, 500, false)}), "U0");
  CHECK_TRACE(f.step({C(1, 800, 400), C(3, 100, 500)}), "D0");  // every tap uses the first key
  // Second left finger while the first still holds: takes the second key, so it is a real hit.
  CHECK_TRACE(f.step({C(1, 800, 400), C(3, 100, 500), C(4, 200, 300)}), "D1");
  // Both keys held: the game has no third hit action, so a third finger produces nothing.
  CHECK_TRACE(f.step({C(1, 800, 400), C(3, 100, 500), C(4, 200, 300), C(5, 50, 50)}), "");
  CHECK_TRACE(f.step({C(1, 800, 400), C(3, 100, 500, false), C(4, 200, 300), C(5, 50, 50)}), "U0");
  CHECK_TRACE(f.step({C(1, 800, 400), C(4, 200, 300, false), C(5, 50, 50, false)}), "U1");
  CHECK_EQ(f.e.keysHeld(), 0);
  // The first key is free again: the next landing takes it even though the second was used last.
  CHECK_TRACE(f.step({C(1, 800, 400), C(6, 100, 500)}), "D0");
}

TEST(aim_only_aux_hits_without_aim_finger_at_last_cursor) {
  Fx f(Mode::AimOnly);
  CHECK_TRACE(f.step({C(1, 800, 400)}), f.M(800, 400));
  CHECK_TRACE(f.step({C(1, 800, 400, false)}), "");
  CHECK_TRACE(f.step({C(2, 100, 500)}), "D0");  // cursor stays where the right hand left it
  CHECK_TRACE(f.step({}), "U0");
}

TEST(aim_only_primary_never_moves_while_not_allowed) {
  Fx f(Mode::AimOnly, kAim, false);
  CHECK_TRACE(f.step({C(1, 800, 400)}), f.M(800, 400));
  CHECK_TRACE(f.step({C(1, 900, 400)}, false), "");
  CHECK_TRACE(f.step({C(1, 950, 400)}), "");  // still the same finger: ignored until lifted
  CHECK_TRACE(f.step({C(2, 950, 400)}), f.M(950, 400));
}

// ---------------------------------------------------------------------------------------------
// Touch mode: two hands

TEST(touch_right_landing_moves_then_presses) {
  Fx f(Mode::Touch);
  CHECK_TRACE(f.step({C(1, 700, 300)}), f.M(700, 300) + " D0");
  CHECK_TRACE(f.step({C(1, 720, 310)}), f.M(720, 310));  // slider: cursor follows, key held
  CHECK_TRACE(f.step({C(1, 720, 310)}), "");
  CHECK_TRACE(f.step({C(1, 720, 310, false)}), "U0");  // cursor stays where it was
}

TEST(touch_right_moves_A_to_B_left_hits_new_position) {
  Fx f(Mode::Touch);
  CHECK_TRACE(f.step({C(1, 700, 300)}), f.M(700, 300) + " D0");
  // The left tap takes the free second key, then the right hand gives its key back (as lazer does
  // on phones): the press comes before the release, so nothing held is let go in between.
  CHECK_TRACE(f.step({C(1, 700, 300), C(2, 100, 500)}), "D1 U0");
  CHECK_TRACE(f.step({C(1, 700, 300), C(2, 100, 500, false)}), "U1");
  // Right moves to B; in the same frame the left finger lands at the same physical spot: the
  // move comes first in the batch, then the press (the first key: the right hand only aims now).
  CHECK_TRACE(f.step({C(3, 100, 500), C(1, 1300, 800)}), f.M(1300, 800) + " D0");
  CHECK_TRACE(f.step({C(1, 1300, 800), C(3, 100, 500, false)}), "U0");
  CHECK_TRACE(f.step({C(1, 1300, 800, false)}), "");
}

TEST(touch_left_two_fingers_alternate_keys_while_right_aims) {
  Fx f(Mode::Touch);
  CHECK_TRACE(f.step({C(1, 900, 400)}), f.M(900, 400) + " D0");
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 500)}), "D1 U0");
  // Stream: each finger lands before the other lifts, so they take the two keys in turn.
  CHECK_TRACE(f.step({C(1, 910, 400), C(2, 100, 500), C(3, 200, 300)}), f.M(910, 400) + " D0");
  CHECK_TRACE(f.step({C(1, 920, 400), C(2, 100, 500, false), C(3, 200, 300)}), "U1 " + f.M(920, 400));
  CHECK_TRACE(f.step({C(1, 920, 400), C(3, 200, 300), C(4, 100, 500)}), "D1");
  CHECK_TRACE(f.step({C(1, 920, 400), C(3, 200, 300, false), C(4, 100, 500)}), "U0");
  CHECK_TRACE(f.step({C(1, 920, 400), C(4, 100, 500, false)}), "U1");
  // A lone tap after a pause takes the first key (a click with the default keys).
  CHECK_TRACE(f.step({C(1, 920, 400), C(5, 100, 500)}), "D0");
  CHECK_TRACE(f.step({C(1, 920, 400), C(5, 100, 500, false)}), "U0");
  // The right hand re-landing presses again, and the next left tap takes the key back.
  CHECK_TRACE(f.step({C(1, 920, 400, false)}), "");
  CHECK_TRACE(f.step({C(6, 1000, 500)}), f.M(1000, 500) + " D0");
  CHECK_TRACE(f.step({C(6, 1000, 500), C(7, 100, 500)}), "D1 U0");
}

TEST(touch_two_left_fingers_in_one_frame_share_the_keys) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  // Key 1 for the first, then the right hand gives key 0 back and the second finger takes it.
  CHECK_TRACE(f.step({C(1, 900, 400), C(3, 200, 300), C(2, 100, 500)}), "D1 U0 D0");
}

TEST(touch_same_frame_landing_is_report_order_independent) {
  const std::string want = [] {
    Fx f(Mode::Touch);
    return f.step({C(1, 900, 400), C(2, 200, 300)});
  }();
  Fx g(Mode::Touch);
  CHECK_TRACE(g.step({C(2, 200, 300), C(1, 900, 400)}), want);
  CHECK_TRACE(want, g.M(900, 400) + " D0 D1");
}

TEST(touch_left_first_hits_at_current_cursor) {
  Fx f(Mode::Touch);
  CHECK_TRACE(f.step({C(2, 100, 500)}), "D0");
  CHECK_TRACE(f.step({C(2, 100, 500), C(1, 900, 400)}), f.M(900, 400) + " D1");
  CHECK_TRACE(f.step({C(2, 100, 500, false), C(1, 900, 400)}), "U0");
  CHECK_TRACE(f.step({C(1, 900, 400, false)}), "U1");
}

TEST(touch_right_lifts_first_left_still_releases) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 500)}), "D1 U0");
  // Lift report: no move, and nothing to release (the key went to the left hand).
  CHECK_TRACE(f.step({C(1, 905, 400, false), C(2, 100, 500)}), "");
  CHECK_TRACE(f.step({C(2, 100, 500)}), "");
  CHECK_TRACE(f.step({C(2, 100, 500, false)}), "U1");
  CHECK_EQ(f.e.keysHeld(), 0);
}

TEST(touch_lift_and_land_in_one_frame_is_release_then_press) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  f.step({C(1, 900, 400), C(2, 100, 300)});
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 300, false), C(3, 200, 600)}), "U1 D0");
  // The same key: one aux finger lifting as the next lands.
  Fx g(Mode::AimOnly);
  CHECK_TRACE(g.step({C(1, 100, 300)}), "D0");
  CHECK_TRACE(g.step({C(1, 100, 300, false), C(2, 200, 600)}), "U0 D0");
}

TEST(touch_fingers_keep_roles_across_zones) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  f.step({C(1, 900, 400), C(2, 100, 500)});
  // Left finger slides into the aim box: stays aux, no cursor move.
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 1000, 500)}), "");
  // Right finger slides into the aux strip: clamped to the aim box's left edge.
  CHECK_TRACE(f.step({C(1, 10, 400), C(2, 1000, 500)}), "M@0," + std::to_string(f.at(10, 400).y));
  CHECK_TRACE(f.step({C(1, 10, 400, false), C(2, 1000, 500)}), "");
  CHECK_TRACE(f.step({C(2, 1000, 500, false)}), "U1");
}

TEST(touch_second_right_finger_never_steals_aim) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 1200, 700)}), "");
  CHECK_TRACE(f.step({C(1, 900, 400, false), C(2, 1200, 700)}), "U0");
  CHECK_TRACE(f.step({C(2, 1250, 700)}), "");  // never promoted
  CHECK_TRACE(f.step({C(2, 1250, 700, false)}), "");
}

TEST(touch_aim_swap_in_one_frame) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  // Old aim lifts while a new right finger lands: release, then move + press for the new one
  // (the same key: one SendInput call delivers the release before the press).
  CHECK_TRACE(f.step({C(1, 900, 400, false), C(2, 1200, 700)}), "U0 " + f.M(1200, 700) + " D0");
}

TEST(touch_contact_outside_both_zones_is_ignored_for_life) {
  Fx f(Mode::Touch, NormRect{0.3, 0.2, 1.0, 0.8});
  CHECK_TRACE(f.step({C(1, 900, 50)}), "");   // above the aim box
  CHECK_TRACE(f.step({C(1, 900, 400)}), "");  // slides in: still ignored
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 50)}), "D0");  // the aux strip is full height
  CHECK_TRACE(f.step({C(1, 900, 400, false), C(2, 100, 50, false)}), "U0");
}

TEST(touch_disable_mid_hold_releases_and_ignores_until_lift) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  f.step({C(1, 900, 400), C(2, 100, 300)});
  f.step({C(1, 900, 400), C(2, 100, 300), C(3, 200, 600)});
  // Focus lost / disabled while both keys are held: both released once.
  CHECK_TRACE(f.step({C(1, 910, 400), C(2, 100, 300), C(3, 200, 600)}, false), "U0 U1");
  CHECK_TRACE(f.step({C(1, 920, 400), C(2, 100, 300), C(3, 200, 600)}, false), "");
  // Re-enabled while the same fingers are down: they stay ignored.
  CHECK_TRACE(f.step({C(1, 930, 400), C(2, 100, 300), C(3, 200, 600)}, true), "");
  CHECK_TRACE(f.step({C(1, 930, 400, false), C(2, 100, 300, false), C(3, 200, 600, false)}, true), "");
  // Only new touches are accepted.
  CHECK_TRACE(f.step({C(5, 900, 400)}), f.M(900, 400) + " D0");
}

TEST(touch_release_all) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  f.step({C(1, 900, 400), C(2, 100, 300)});
  f.step({C(1, 900, 400), C(2, 100, 300), C(3, 200, 600)});
  f.b.clear();
  f.e.releaseAll(f.b);
  CHECK_TRACE(trace(f.b), "U0 U1");
  CHECK_EQ(f.e.keysHeld(), 0);
  f.b.clear();
  f.e.releaseAll(f.b);  // a second release is a no-op
  CHECK_TRACE(trace(f.b), "");
}

TEST(touch_confidence_loss_releases) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  CHECK_TRACE(f.step({C(1, 950, 400, true, false)}), "U0");  // no move to the palm position
  // A contact that is unconfident from the start never produces output.
  CHECK_TRACE(f.step({C(2, 900, 400, true, false)}), "");
}

TEST(touch_missing_contact_is_an_implicit_lift) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  f.step({C(1, 900, 400), C(2, 100, 300)});
  // Both previous fingers are absent from a complete frame: they lifted. The new right-hand
  // finger becomes the aim in the same frame.
  CHECK_TRACE(f.step({C(3, 1200, 200)}), "U1 " + f.M(1200, 200) + " D0");
  CHECK_TRACE(f.step({}), "U0");
}

TEST(touch_lift_report_with_junk_position_uses_last_position) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  CHECK_TRACE(f.step({C(1, 0, 0, false)}), "U0");
  PixelPoint p;
  CHECK(f.e.cursor(p) && p == f.at(900, 400));
}

TEST(touch_physically_held_key_is_skipped) {
  Fx f(Mode::Touch);
  // Key 0 is held on the keyboard: pressing it again would be no new edge for the game.
  CHECK_TRACE(f.step({C(1, 900, 400)}, true, 1), f.M(900, 400) + " D1");
  // A left tap finds no free key: the right hand gives its key back and the left finger takes it.
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 300)}, true, 1), "U1 D1");
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 300, false), C(3, 100, 300)}, true, 0), "U1 D0");
  // Both keys held on the keyboard: no hit at all, only aiming.
  Fx g(Mode::Touch);
  CHECK_TRACE(g.step({C(1, 900, 400)}, true, 3), g.M(900, 400));
  CHECK_TRACE(g.step({C(1, 900, 400), C(2, 100, 300)}, true, 3), "");
}

TEST(touch_keyboard_press_takes_the_aim_key_back) {
  Fx f(Mode::Touch);
  CHECK_TRACE(f.step({C(1, 700, 300)}), f.M(700, 300) + " D0");
  // The left hand hits on the keyboard: the resting right hand no longer holds a key, so the game
  // does not follow sliders with nothing pressed.
  CHECK_TRACE(f.handBack(), "U0");
  CHECK_EQ(f.e.keysHeld(), 0);
  CHECK_TRACE(f.handBack(), "");  // nothing more to give back
  CHECK_TRACE(f.step({C(1, 720, 310)}), f.M(720, 310));  // still aims
  CHECK_TRACE(f.step({C(1, 720, 310), C(2, 100, 500)}), "D0");  // an aux tap has a key to take
  CHECK_TRACE(f.handBack(), "");  // aux fingers keep their keys
  CHECK_TRACE(f.step({C(1, 720, 310), C(2, 100, 500, false)}), "U0");
  CHECK_TRACE(f.step({C(1, 720, 310, false)}), "");  // the lift has nothing left to release
  CHECK_TRACE(f.step({C(3, 800, 300)}), f.M(800, 300) + " D0");  // a new landing presses again
  CHECK_TRACE(f.step({C(3, 800, 300, false)}), "U0");
}

TEST(touch_keyboard_press_then_landing_uses_a_free_key) {
  Fx f(Mode::Touch);
  CHECK_TRACE(f.step({C(1, 700, 300)}), f.M(700, 300) + " D0");
  // Physical key 1 goes down: the aim finger gives key 0 back; key 1 stays the keyboard's.
  CHECK_TRACE(f.handBack(), "U0");
  CHECK_TRACE(f.step({C(1, 700, 300), C(2, 900, 500)}, true, 2), "");  // second right finger: ignored
  CHECK_TRACE(f.step({C(1, 700, 300, false)}, true, 2), "");
  CHECK_TRACE(f.step({C(3, 900, 500)}, true, 2), f.M(900, 500) + " D0");
  // Without the aux strip every finger is an aim finger: all of them give their keys back.
  Fx g(Mode::Touch, NormRect{0, 0, 1, 1});
  g.step({C(1, 300, 300)});
  g.step({C(1, 300, 300), C(2, 1200, 700)});
  CHECK_TRACE(g.handBack(), "U0 U1");
  CHECK_TRACE(g.step({C(1, 300, 300, false), C(2, 1200, 700, false)}), "");
}

TEST(aim_only_keyboard_press_changes_nothing) {
  Fx f(Mode::AimOnly);
  f.step({C(1, 800, 400)});
  CHECK_TRACE(f.step({C(1, 800, 400), C(2, 100, 500)}), "D0");
  CHECK_TRACE(f.handBack(), "");  // the aim finger holds nothing; the aux finger keeps its key
  CHECK_TRACE(f.step({C(1, 800, 400), C(2, 100, 500, false)}), "U0");
}

TEST(touch_without_aux_strip_every_finger_taps_where_it_lands) {
  Fx f(Mode::Touch, NormRect{0, 0, 1, 1});
  CHECK_TRACE(f.step({C(1, 300, 300)}), f.M(300, 300) + " D0");
  CHECK_TRACE(f.step({C(1, 300, 300), C(2, 1200, 700)}), f.M(1200, 700) + " D1");
  CHECK_TRACE(f.step({C(1, 320, 300), C(2, 1200, 700)}), "");  // the newest finger drives the cursor
  CHECK_TRACE(f.step({C(1, 320, 300, false), C(2, 1200, 700)}), "U0");
  CHECK_TRACE(f.step({C(2, 1210, 700)}), f.M(1210, 700));
  CHECK_TRACE(f.step({C(2, 1210, 700, false)}), "U1");
}

TEST(touch_aux_switched_off_left_area_is_ignored) {
  Fx f(Mode::Touch, kAim, false);
  CHECK_TRACE(f.step({C(1, 100, 500)}), "");  // left of the box, strip switched off
  CHECK_TRACE(f.step({C(1, 100, 500), C(2, 900, 400)}), f.M(900, 400) + " D0");
  CHECK_TRACE(f.step({C(1, 100, 500), C(2, 900, 400), C(3, 1000, 600)}), f.M(1000, 600) + " D1");
}

TEST(configure_releases_and_ignores_current_fingers) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  f.step({C(1, 900, 400), C(2, 100, 300)});
  f.step({C(1, 900, 400), C(2, 100, 300), C(3, 200, 600)});
  f.b.clear();
  f.e.configure(EngineConfig{Mode::AimOnly, makeMapper(kPad, kAim, kScreen)}, f.b);
  CHECK_TRACE(trace(f.b), "U0 U1");
  PixelPoint p;
  CHECK(!f.e.cursor(p));
  CHECK_TRACE(f.step({C(1, 950, 400), C(2, 100, 300)}), "");
  CHECK_TRACE(f.step({C(3, 950, 400)}), f.M(950, 400));
}

TEST(fingers_down_counts_any_role) {
  Fx f(Mode::Touch, NormRect{0.3, 0.2, 1.0, 0.8});
  f.step({C(1, 900, 50)});  // ignored finger still counts for the mouse filter
  CHECK_EQ(f.e.fingersDown(), 1);
  f.step({C(1, 900, 50), C(2, 900, 400)});
  CHECK_EQ(f.e.fingersDown(), 2);
  f.step({});
  CHECK_EQ(f.e.fingersDown(), 0);
}

TEST(pointer_fingers_exclude_palms) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400), C(2, 100, 300, true, false)});  // finger + palm landing together
  CHECK_EQ(f.e.fingersDown(), 2);
  CHECK_EQ(f.e.pointerFingers(), 1);
  f.step({C(2, 100, 300, true, false)});
  CHECK_EQ(f.e.pointerFingers(), 0);
}

TEST(reset_forgets_fingers_without_output) {
  Fx f(Mode::Touch);
  f.step({C(1, 900, 400)});
  f.b.clear();
  f.e.releaseAll(f.b);
  f.e.reset();
  CHECK_EQ(f.e.fingersDown(), 0);
  // A recycled id after reset is a new touch.
  CHECK_TRACE(f.step({C(1, 900, 400)}), f.M(900, 400) + " D0");
}

TEST(single_hit_key_overlapping_fingers_cannot_re_press) {
  Fx f(Mode::Touch);
  f.b.clear();
  f.e.configure(EngineConfig{Mode::Touch, makeMapper(kPad, kAim, kScreen), 1}, f.b);
  CHECK_TRACE(f.step({C(1, 900, 400)}), f.M(900, 400) + " D0");
  // A left tap takes the only key from the right hand: a release and a real new press.
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 300)}), "U0 D0");
  // A second left finger while the first holds it: no free key, no press.
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 300), C(3, 200, 300)}), "");
  CHECK_TRACE(f.step({C(1, 900, 400), C(2, 100, 300, false), C(3, 200, 300)}), "U0");
  CHECK_TRACE(f.step({C(1, 900, 400, false), C(3, 200, 300, false)}), "");
  CHECK_TRACE(f.step({C(4, 100, 300)}), "D0");  // free again: every landing uses key 0
  CHECK_TRACE(f.step({}), "U0");
}
