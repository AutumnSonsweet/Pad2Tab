// Merges a physical key and the same injected hit key into one logical key, so the game never sees
// the key go up while either still holds it. A physical press is always a real new press for the
// game, even while Pad2Tab holds the key (then it becomes an up + down); only a physical release is
// held back while Pad2Tab still holds the key. Pure state; the caller serialises access.
#pragma once

namespace p2t {

class KeyMerge {
 public:
  // Aux finger(s) started holding the key. Returns true if a key-down must be injected.
  bool auxPress() {
    aux_ = true;
    return !physical_;
  }
  // Last aux finger left. Returns true if a key-up must be injected.
  bool auxRelease() {
    if (!aux_) return false;
    aux_ = false;
    return !physical_;
  }
  enum class Down {
    Pass,     // let it through: a press while Pad2Tab does not hold the key, or an auto-repeat
    Repress,  // a fresh press while Pad2Tab holds the key: the game would see only a repeat, so the
              // caller swallows it and injects an up and a down instead (the key stays down)
  };
  // Physical key-down (including auto-repeat).
  Down physicalDown() {
    const bool fresh = !physical_;
    physical_ = true;
    return fresh && aux_ ? Down::Repress : Down::Pass;
  }
  // Physical key-up. Returns true if the event may pass; while aux still holds it is swallowed
  // and the aux release later produces the single key-up.
  bool physicalUp() {
    physical_ = false;
    return !aux_;
  }
  bool auxHeld() const { return aux_; }
  bool physicalHeld() const { return physical_; }
  void reset() { aux_ = physical_ = false; }
  // Re-learn the physical state (aux key changed, or a key-up may have been missed).
  void setPhysical(bool down) { physical_ = down; }

 private:
  bool aux_ = false;
  bool physical_ = false;
};

}  // namespace p2t
