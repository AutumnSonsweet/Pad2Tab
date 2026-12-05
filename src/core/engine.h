// Contact state machine for both modes. Consumes complete frames and produces an ordered,
// allocation-free batch of output operations: absolute cursor moves and hit-key edges. All output
// goes through one SendInput call per frame, so a press always lands after the move before it.
// No Win32 calls: replay-testable.
#pragma once
#include "core/mapping.h"
#include "core/types.h"

namespace p2t {

constexpr int kHitKeys = 2;  // osu! has two hit actions

enum class OpType : uint8_t {
  Move,     // absolute cursor move to pt
  KeyDown,  // hit key `key` pressed
  KeyUp,    // hit key `key` released
};

struct Op {
  OpType type = OpType::Move;
  uint8_t key = 0;
  PixelPoint pt{};
};

struct OutputBatch {
  static constexpr size_t kMaxOps = 2 * kHitKeys + 3 * kMaxContacts;
  Op ops[kMaxOps];
  uint32_t opCount = 0;

  void clear() { opCount = 0; }
  bool empty() const { return opCount == 0; }
  void move(PixelPoint pt);
  void keyDown(int key);
  void keyUp(int key);
};

enum class Role : uint8_t {
  Ignored,  // never produces output (outside the zones, extra finger, landed while disabled ...)
  Aim,      // aim-box finger: drives the cursor; in touch mode its landing also presses a hit key,
            // which it gives back when an aux finger taps or a key is pressed on the keyboard
            // (from then on it only aims)
  Aux,      // aux-strip finger: its landing presses a hit key at the current cursor position
};

struct EngineConfig {
  Mode mode = Mode::AimOnly;
  Mapper mapper{};  // mapper.auxZone: the aux strip exists and is switched on
  int keyCount = kHitKeys;  // 1: only key 0 (a landing while another aux finger holds it does not hit)
};

// UI preview of what the engine currently tracks.
struct ContactView {
  int32_t rawX = 0, rawY = 0;
  Role role = Role::Ignored;
  bool active = false;  // drives the cursor or holds a hit key
};

class Engine {
 public:
  static constexpr size_t kMaxTracks = 16;

  // Replaces the configuration. Releases everything first; current fingers are ignored
  // until lifted (only new touches are accepted after a change).
  void configure(const EngineConfig& cfg, OutputBatch& out);

  // `allowed` = output is permitted right now (enabled, target app in front, not editing).
  // New fingers that land while not allowed stay ignored for their whole lifetime.
  // `busyKeys` bit k = hit key k is held on the physical keyboard: pressing it again would not
  // be a new edge for the game, so landings use the other key.
  void process(const Frame& frame, bool allowed, OutputBatch& out, uint32_t busyKeys = 0);

  // A key was pressed on the physical keyboard (the left hand hits there, see core/press_filter.h):
  // aim fingers give back the hit keys they hold and from then on only aim, as on an aux tap.
  // Aux fingers keep theirs.
  void handBack(OutputBatch& out);

  // Release held keys and ignore current fingers until they lift. The cursor stays.
  void releaseAll(OutputBatch& out);

  // Forget every tracked finger without output (call after releaseAll): for a new device or
  // after resume, where contact ids start over.
  void reset();

  uint32_t fingersDown() const;     // tracked, not lifting (any role)
  uint32_t pointerFingers() const;  // fingers Windows would move its own pointer with (no palms)
  uint32_t keysHeld() const;        // bit k = hit key k is held by a finger
  bool cursor(PixelPoint& pt) const;  // last cursor position sent since configure()
  const EngineConfig& config() const { return cfg_; }
  size_t snapshot(ContactView* out, size_t max) const;

 private:
  struct Track {
    bool used = false;
    uint32_t hidId = 0;
    Role role = Role::Ignored;
    bool seen = false;
    bool lifting = false;
    bool palm = false;       // reported without Confidence at some point
    bool isNew = false;
    bool candidate = false;  // new and eligible for a role
    int32_t rawX = 0, rawY = 0;
    PixelPoint pt{};
    int8_t key = -1;  // hit key held by this finger
  };

  Track* find(uint32_t hidId);
  Track* alloc();
  void sortedNew(Track** out, size_t& n, Role role);
  void classifyNew();
  int acquireKey(uint32_t busyKeys);
  void pressAux(Track& t, uint32_t busyKeys, OutputBatch& out);
  void releaseKey(Track& t, OutputBatch& out);
  void ignoreAll();

  EngineConfig cfg_{};
  Track tracks_[kMaxTracks]{};
  int cursorTrack_ = -1;  // index of the finger driving the cursor
  bool keyHeld_[kHitKeys]{};
  PixelPoint cursorPt_{};
  bool hasCursor_ = false;
};

}  // namespace p2t
