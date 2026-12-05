#include "core/engine.h"

namespace p2t {

// ---------------------------------------------------------------------------------------------
// OutputBatch

void OutputBatch::move(PixelPoint pt) {
  if (opCount < kMaxOps) ops[opCount++] = Op{OpType::Move, 0, pt};
}

void OutputBatch::keyDown(int key) {
  if (opCount < kMaxOps) ops[opCount++] = Op{OpType::KeyDown, uint8_t(key), {}};
}

void OutputBatch::keyUp(int key) {
  if (opCount < kMaxOps) ops[opCount++] = Op{OpType::KeyUp, uint8_t(key), {}};
}

// ---------------------------------------------------------------------------------------------
// Engine helpers

Engine::Track* Engine::find(uint32_t hidId) {
  for (auto& t : tracks_)
    if (t.used && t.hidId == hidId) return &t;
  return nullptr;
}

Engine::Track* Engine::alloc() {
  for (auto& t : tracks_)
    if (!t.used) {
      t = Track{};
      t.used = true;
      return &t;
    }
  return nullptr;
}

uint32_t Engine::fingersDown() const {
  uint32_t n = 0;
  for (const auto& t : tracks_)
    if (t.used && !t.lifting) ++n;
  return n;
}

uint32_t Engine::pointerFingers() const {
  uint32_t n = 0;
  for (const auto& t : tracks_)
    if (t.used && !t.lifting && !t.palm) ++n;
  return n;
}

uint32_t Engine::keysHeld() const {
  uint32_t m = 0;
  for (int k = 0; k < kHitKeys; ++k)
    if (keyHeld_[k]) m |= 1u << k;
  return m;
}

bool Engine::cursor(PixelPoint& pt) const {
  pt = cursorPt_;
  return hasCursor_;
}

void Engine::reset() {
  for (auto& t : tracks_) t = Track{};
  for (bool& k : keyHeld_) k = false;
  cursorTrack_ = -1;
}

size_t Engine::snapshot(ContactView* out, size_t max) const {
  size_t n = 0;
  for (size_t i = 0; i < kMaxTracks; ++i) {
    const Track& t = tracks_[i];
    if (!t.used || n >= max) continue;
    out[n++] = ContactView{t.rawX, t.rawY, t.role, int(i) == cursorTrack_ || t.key >= 0};
  }
  return n;
}

void Engine::ignoreAll() {
  for (auto& t : tracks_)
    if (t.used) {
      t.role = Role::Ignored;
      t.candidate = false;
    }
  cursorTrack_ = -1;
}

// A landing takes the first key whenever it is free, so a tap is always the same input (with the
// default left mouse button: a click, in menus as well as in gameplay). The second key covers a
// finger that lands while the first is held, so overlapping fingers alternate the two keys. With
// both held (by fingers or the physical keyboard) the game has no free hit action left, so the
// landing produces no press.
int Engine::acquireKey(uint32_t busyKeys) {
  for (int k = 0; k < cfg_.keyCount; ++k)
    if (!keyHeld_[k] && !(busyKeys & (1u << k))) {
      keyHeld_[k] = true;
      return k;
    }
  return -1;
}

void Engine::pressAux(Track& t, uint32_t busyKeys, OutputBatch& out) {
  const int k = acquireKey(busyKeys);
  if (k < 0) return;
  t.key = int8_t(k);
  out.keyDown(k);
}

void Engine::releaseKey(Track& t, OutputBatch& out) {
  if (t.key < 0) return;
  keyHeld_[t.key] = false;
  out.keyUp(t.key);
  t.key = -1;
}

// ---------------------------------------------------------------------------------------------
// Configuration and release

void Engine::configure(const EngineConfig& cfg, OutputBatch& out) {
  releaseAll(out);
  cfg_ = cfg;
  if (cfg_.keyCount < 1 || cfg_.keyCount > kHitKeys) cfg_.keyCount = kHitKeys;
  hasCursor_ = false;
}

// The keyboard press already reached the game when this runs (the hook passes it on before the
// input thread is told), so whatever the game saw held stays held, as with an aux tap.
void Engine::handBack(OutputBatch& out) {
  for (auto& t : tracks_)
    if (t.used && !t.lifting && t.role == Role::Aim) releaseKey(t, out);
}

void Engine::releaseAll(OutputBatch& out) {
  for (int k = 0; k < kHitKeys; ++k)
    if (keyHeld_[k]) {
      keyHeld_[k] = false;
      out.keyUp(k);
    }
  for (auto& t : tracks_) t.key = -1;
  ignoreAll();
}

// ---------------------------------------------------------------------------------------------
// Frame processing

void Engine::process(const Frame& f, bool allowed, OutputBatch& out, uint32_t busyKeys) {
  if (!allowed) {
    bool holding = keysHeld() != 0;
    for (const auto& t : tracks_) holding = holding || (t.used && t.role != Role::Ignored);
    if (holding) releaseAll(out);  // also demotes the cursor finger: no moves while not allowed
  }

  for (auto& t : tracks_)
    if (t.used) {
      t.seen = false;
      t.isNew = false;
      t.candidate = false;
    }

  for (uint32_t i = 0; i < f.count; ++i) {
    const ContactSample& c = f.contacts[i];
    Track* t = find(c.id);
    if (!t) {
      if (!c.tip) continue;  // lift of a finger we never saw land
      t = alloc();
      if (!t) continue;
      t->hidId = c.id;
      t->isNew = true;
      t->seen = true;
      t->rawX = c.x;
      t->rawY = c.y;
      t->role = Role::Ignored;
      t->palm = !c.confidence;
      t->candidate = allowed && c.confidence;
      continue;
    }
    if (t->seen) continue;  // duplicate id in one frame
    t->seen = true;
    if (!c.tip) {
      t->lifting = true;  // keep the last touching position: lift reports may carry junk
    } else if (!c.confidence) {
      t->lifting = true;  // palm / accidental contact: let go
      t->palm = true;
    } else {
      t->rawX = c.x;
      t->rawY = c.y;
    }
  }

  // A complete frame lists every contact on the surface: absence means the finger is gone.
  for (auto& t : tracks_)
    if (t.used && !t.seen) t.lifting = true;

  classifyNew();

  // 1) Releases first: a lift and a landing in the same frame are a real release + press, and
  //    the released key is free again for the landing.
  for (auto& t : tracks_)
    if (t.used && t.lifting) releaseKey(t, out);

  // 2) Cursor. Each newly landed aim finger moves the cursor to itself (and, in touch mode, presses
  //    there); the newest one keeps driving it. Otherwise the current cursor finger follows.
  Track* fresh[kMaxTracks];
  size_t n = 0;
  sortedNew(fresh, n, Role::Aim);
  const Mapper& m = cfg_.mapper;
  if (n > 0) {
    for (size_t i = 0; i < n; ++i) {
      Track& t = *fresh[i];
      t.pt = mapClamped(m, t.rawX, t.rawY);
      out.move(t.pt);
      cursorPt_ = t.pt;
      hasCursor_ = true;
      if (cfg_.mode == Mode::Touch) {
        const int k = acquireKey(busyKeys);
        if (k >= 0) {
          t.key = int8_t(k);
          out.keyDown(k);
        }
      }
      cursorTrack_ = int(&t - tracks_);
    }
  } else if (cursorTrack_ >= 0) {
    Track& t = tracks_[cursorTrack_];
    if (t.used && !t.lifting) {
      const PixelPoint np = mapClamped(m, t.rawX, t.rawY);
      if (np != t.pt) {
        t.pt = np;
        out.move(np);
        cursorPt_ = np;
        hasCursor_ = true;
      }
    }
  }

  // 3) Aux presses, at the cursor position set above. On lift the cursor simply stays.
  //    As in lazer's own touch input on phones: an aux tap ends the press of an aim finger that
  //    was already down, which from then on only aims, so the aux fingers have both keys for
  //    alternating (overlapping taps take different keys). The aux key goes down before the aim
  //    key goes up, so whatever the game saw held is never let go in between.
  sortedNew(fresh, n, Role::Aux);
  if (n > 0) {
    for (size_t i = 0; i < n; ++i) pressAux(*fresh[i], busyKeys, out);
    for (auto& t : tracks_)
      if (t.used && !t.isNew && !t.lifting && t.role == Role::Aim) releaseKey(t, out);
    // An aux finger that found both keys taken gets the key the aim finger just gave back.
    for (size_t i = 0; i < n; ++i)
      if (fresh[i]->key < 0) pressAux(*fresh[i], busyKeys, out);
  }

  // 4) Retire lifted fingers.
  for (size_t i = 0; i < kMaxTracks; ++i) {
    Track& t = tracks_[i];
    if (!t.used || !t.lifting) continue;
    if (int(i) == cursorTrack_) cursorTrack_ = -1;
    t = Track{};
  }
}

// New fingers with `role`, in ascending contact-id order so the result never depends on the
// order of the HID reports within a frame.
void Engine::sortedNew(Track** out, size_t& n, Role role) {
  n = 0;
  for (auto& t : tracks_)
    if (t.used && t.isNew && !t.lifting && t.role == role) out[n++] = &t;
  for (size_t i = 1; i < n; ++i)
    for (size_t j = i; j > 0 && out[j]->hidId < out[j - 1]->hidId; --j) {
      Track* tmp = out[j];
      out[j] = out[j - 1];
      out[j - 1] = tmp;
    }
}

void Engine::classifyNew() {
  Track* cand[kMaxTracks];
  size_t n = 0;
  for (auto& t : tracks_)
    if (t.used && t.isNew && t.candidate) cand[n++] = &t;
  for (size_t i = 1; i < n; ++i)
    for (size_t j = i; j > 0 && cand[j]->hidId < cand[j - 1]->hidId; --j) {
      Track* tmp = cand[j];
      cand[j] = cand[j - 1];
      cand[j - 1] = tmp;
    }

  const Mapper& m = cfg_.mapper;
  const bool tap = cfg_.mode == Mode::Touch;
  bool hasAim = false;
  for (const auto& t : tracks_)
    if (t.used && !t.isNew && !t.lifting && t.role == Role::Aim) hasAim = true;
  for (size_t i = 0; i < n; ++i) {
    Track& t = *cand[i];
    if (m.auxZone && inAuxZone(m, t.rawX, t.rawY)) {
      t.role = Role::Aux;
    } else if (!tap) {
      // AimOnly: the first finger anywhere else drives the cursor (clamped to the box edge);
      // further fingers never steal it.
      t.role = hasAim ? Role::Ignored : Role::Aim;
      hasAim = true;
    } else if (!inAimRect(m, t.rawX, t.rawY)) {
      t.role = Role::Ignored;  // started outside both zones: ignored for its whole lifetime
    } else if (!m.auxZone) {
      t.role = Role::Aim;  // no aux strip: every finger taps where it lands, the newest aims
    } else if (!hasAim) {
      t.role = Role::Aim;
      hasAim = true;
    } else {
      t.role = Role::Ignored;  // with an aux strip a second right-hand finger never steals the aim
    }
  }
}

}  // namespace p2t
