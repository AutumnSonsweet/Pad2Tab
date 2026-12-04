// Full input path on the real device descriptor: HID report bytes built with HidP_Set* from the
// touchpad's saved preparsed data -> parseTouchReport -> FrameAssembler -> Engine.
#include <windows.h>

// clang-format off
#include <hidsdi.h>
#include <hidpi.h>
// clang-format on

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "core/engine.h"
#include "core/frame_assembler.h"
#include "platform/hid_touchpad.h"
#include "test.h"

using namespace p2t;

namespace {

bool loadBlob(const char* name, std::vector<uint8_t>& out) {
  const std::string path = std::string(P2T_TEST_DATA_DIR) + "/" + name;
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  uint8_t buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
  std::fclose(f);
  return !out.empty();
}

struct Device {
  TouchpadInfo info;
  bool ok = false;
  Device() {
    std::wstring err;
    ok = loadBlob("touchpad_21TU.preparsed", info.preparsed) &&
         analyzePreparsed(info.preparsed.data(), info.preparsed.size(), info, err);
    if (!ok) std::printf("  SKIP: no usable tests/data/touchpad_21TU.preparsed (%ls)\n", err.c_str());
  }
  PHIDP_PREPARSED_DATA pp() const { return reinterpret_cast<PHIDP_PREPARSED_DATA>(const_cast<uint8_t*>(info.preparsed.data())); }

  // Build the report sequence for one frame (hybrid split when the frame exceeds the slots).
  std::vector<std::vector<uint8_t>> frame(const std::vector<ContactSample>& cs, uint32_t scan) const {
    std::vector<std::vector<uint8_t>> reports;
    size_t i = 0;
    do {
      std::vector<uint8_t> r(info.inputReportBytes, 0);
      auto rep = reinterpret_cast<PCHAR>(r.data());
      const ULONG len = ULONG(r.size());
      HidP_InitializeReportForID(HidP_Input, info.touchReportId, pp(), rep, len);
      const ULONG count = reports.empty() ? ULONG(cs.size()) : 0;
      if (info.hasContactCount)
        HidP_SetUsageValue(HidP_Input, 0x0D, info.contactCountLink, 0x54, count, pp(), rep, len);
      if (info.hasScanTime) HidP_SetUsageValue(HidP_Input, 0x0D, info.scanTimeLink, 0x56, scan, pp(), rep, len);
      for (uint32_t s = 0; s < info.slotCount && i < cs.size(); ++s, ++i) {
        const ContactSample& c = cs[i];
        const USHORT link = info.slots[s].link;
        HidP_SetUsageValue(HidP_Input, 0x0D, link, 0x51, c.id, pp(), rep, len);
        HidP_SetUsageValue(HidP_Input, 0x01, link, 0x30, ULONG(c.x), pp(), rep, len);
        HidP_SetUsageValue(HidP_Input, 0x01, link, 0x31, ULONG(c.y), pp(), rep, len);
        USAGE on[2];
        ULONG n = 0;
        if (c.tip) on[n++] = 0x42;
        if (c.confidence && info.slots[s].hasConfidence) on[n++] = 0x47;
        if (n) HidP_SetUsages(HidP_Input, 0x0D, link, on, &n, pp(), rep, len);
      }
      reports.push_back(std::move(r));
    } while (i < cs.size());
    return reports;
  }
};

ContactSample C(uint32_t id, int x, int y, bool tip = true) { return ContactSample{id, tip, true, x, y}; }

}  // namespace

TEST(hid_descriptor_of_21TU) {
  Device d;
  if (!d.ok) return;
  CHECK_EQ(d.info.range.minX, 0);
  CHECK_EQ(d.info.range.maxX, 1481);
  CHECK_EQ(d.info.range.minY, 0);
  CHECK_EQ(d.info.range.maxY, 911);
  CHECK(d.info.widthMm > 110 && d.info.widthMm < 125);
  CHECK(d.info.heightMm > 65 && d.info.heightMm < 80);
  CHECK(d.info.slotCount >= 1);
  CHECK(d.info.hasContactCount);
}

TEST(hid_report_round_trip) {
  Device d;
  if (!d.ok) return;
  const auto reps = d.frame({C(7, 1481, 911), C(2, 0, 0, false)}, 1234);
  ParsedReport p;
  CHECK(parseTouchReport(d.info, reps[0].data(), ULONG(reps[0].size()), p));
  CHECK(p.hasContactCount);
  CHECK_EQ(p.contactCount, 2);
  if (d.info.slotCount >= 2) {
    CHECK_EQ(p.slotCount, 2);
    CHECK_EQ(p.slots[0].id, 7);
    CHECK(p.slots[0].tip);
    CHECK_EQ(p.slots[0].x, 1481);
    CHECK_EQ(p.slots[0].y, 911);
    CHECK(!p.slots[1].tip);
  }
  // A report with a different report id is not a touch report.
  std::vector<uint8_t> other = reps[0];
  other[0] = uint8_t(other[0] + 1);
  CHECK(!parseTouchReport(d.info, other.data(), ULONG(other.size()), p));
}

TEST(hid_full_path_two_hands_and_reversed_slot_order) {
  Device d;
  if (!d.ok) return;
  auto run = [&](bool reversed) {
    FrameAssembler a;
    Engine e;
    OutputBatch b;
    e.configure(EngineConfig{Mode::Touch, makeMapper(d.info.range, NormRect{0.3, 0, 1, 1}, PixelRect{0, 0, 2880, 1920})}, b);
    std::string log;
    uint32_t scan = 100;
    auto feed = [&](std::vector<ContactSample> cs) {
      if (reversed) std::reverse(cs.begin(), cs.end());
      for (const auto& r : d.frame(cs, scan)) {
        ParsedReport p;
        Frame f;
        if (!parseTouchReport(d.info, r.data(), ULONG(r.size()), p)) {
          log += "!parse ";
          continue;
        }
        if (!a.feed(p, f)) continue;
        b.clear();
        e.process(f, true, b);
        for (uint32_t i = 0; i < b.opCount; ++i) {
          const Op& op = b.ops[i];
          if (op.type == OpType::KeyDown) log += "KD" + std::to_string(op.key) + " ";
          if (op.type == OpType::KeyUp) log += "KU" + std::to_string(op.key) + " ";
          if (op.type == OpType::Move) log += "M@" + std::to_string(op.pt.x) + "," + std::to_string(op.pt.y) + " ";
        }
        log += "| ";
      }
      scan += 80;
    };
    feed({C(1, 700, 300)});                                   // right lands at A
    feed({C(1, 1300, 800), C(2, 100, 500)});                  // right moves to B, left lands
    feed({C(1, 1300, 800), C(2, 100, 500, false)});           // left lifts
    feed({C(1, 1300, 800), C(3, 120, 520), C(4, 1400, 100)}); // left again + stray right finger
    feed({C(1, 1300, 800, false), C(3, 120, 520), C(4, 1400, 100)});
    feed({C(3, 120, 520, false), C(4, 1400, 100, false)});
    return log;
  };
  const std::string fwd = run(false), rev = run(true);
  CHECK(fwd == rev);
  if (fwd != rev) std::printf("    fwd: %s\n    rev: %s\n", fwd.c_str(), rev.c_str());
  CHECK(fwd.find("!parse") == std::string::npos);
  // Right landing + two left taps = three presses and three releases; the stray right finger and
  // the left hand never move the cursor: one move for the landing, one for A -> B.
  size_t kd = 0, ku = 0, mv = 0;
  for (size_t p = fwd.find("KD"); p != std::string::npos; p = fwd.find("KD", p + 1)) ++kd;
  for (size_t p = fwd.find("KU"); p != std::string::npos; p = fwd.find("KU", p + 1)) ++ku;
  for (size_t p = fwd.find("M@"); p != std::string::npos; p = fwd.find("M@", p + 1)) ++mv;
  CHECK_EQ(kd, 3);
  CHECK_EQ(ku, 3);
  CHECK_EQ(mv, 2);
}
