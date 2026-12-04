#include <initializer_list>

#include "core/frame_assembler.h"
#include "test.h"

using namespace p2t;

namespace {
ParsedReport report(uint32_t count, std::initializer_list<ContactSample> slots, uint32_t scan = 7,
                    uint32_t slotCount = 0) {
  ParsedReport r;
  r.hasContactCount = true;
  r.contactCount = count;
  r.hasScanTime = true;
  r.scanTime = scan;
  for (const auto& s : slots) r.slots[r.slotCount++] = s;
  // Unused trailing slots are zero-filled on real devices.
  while (r.slotCount < slotCount) r.slots[r.slotCount++] = ContactSample{0, false, false, 0, 0};
  return r;
}
ContactSample C(uint32_t id, int x, int y, bool tip = true) { return ContactSample{id, tip, true, x, y}; }
}  // namespace

TEST(assembler_parallel_mode_ignores_padding_slots) {
  FrameAssembler a;
  Frame f;
  CHECK(a.feed(report(2, {C(3, 10, 20), C(5, 30, 40)}, 1, 5), f));
  CHECK_EQ(f.count, 2);
  CHECK_EQ(f.contacts[0].id, 3);
  CHECK_EQ(f.contacts[1].id, 5);
}

TEST(assembler_hybrid_frame_spans_reports) {
  FrameAssembler a;
  Frame f;
  // Device reports 2 fingers per report; frame of 3 contacts takes two reports.
  CHECK(!a.feed(report(3, {C(1, 1, 1), C(2, 2, 2)}, 9), f));
  CHECK(a.feed(report(0, {C(3, 3, 3), C(0, 0, 0, false)}, 9), f));
  CHECK_EQ(f.count, 3);
  CHECK_EQ(f.contacts[2].id, 3);
  CHECK_EQ(f.scanTime, 9);
}

TEST(assembler_frame_spans_messages_and_orphans_are_dropped) {
  FrameAssembler a;
  Frame f;
  // Continuation without its first report: nothing to attach to, and not an empty frame.
  CHECK(!a.feed(report(0, {C(1, 1, 1)}, 4), f));
  // Scan time mismatch between first and continuation report: drop the frame.
  CHECK(!a.feed(report(2, {C(1, 1, 1)}, 5), f));
  CHECK(!a.feed(report(0, {C(2, 2, 2)}, 6), f));
  CHECK_EQ(a.droppedFrames(), 1);
  // Incomplete frame superseded by a new first report.
  CHECK(!a.feed(report(2, {C(1, 1, 1)}, 7), f));
  CHECK(a.feed(report(1, {C(1, 5, 5)}, 8), f));
  CHECK_EQ(a.droppedFrames(), 2);
  CHECK_EQ(f.count, 1);
  CHECK_EQ(f.contacts[0].x, 5);
}

TEST(assembler_duplicate_ids_still_complete) {
  FrameAssembler a;
  Frame f;
  CHECK(!a.feed(report(3, {C(1, 1, 1), C(1, 9, 9)}, 2), f));
  CHECK(a.feed(report(0, {C(2, 2, 2)}, 2), f));
  CHECK_EQ(f.count, 2);
  CHECK_EQ(f.contacts[0].x, 1);
}

TEST(assembler_without_contact_count) {
  FrameAssembler a;
  Frame f;
  ParsedReport r;
  r.slots[0] = C(1, 1, 1);
  r.slots[1] = C(2, 2, 2, false);
  r.slotCount = 2;
  CHECK(a.feed(r, f));
  CHECK_EQ(f.count, 1);  // only touching slots; lifts are detected by absence
}

TEST(assembler_empty_report_is_an_empty_frame) {
  FrameAssembler a;
  Frame f;
  f.count = 3;
  CHECK(a.feed(report(0, {}, 9, 5), f));  // zero count, nothing touching: surface empty
  CHECK_EQ(f.count, 0);
  CHECK(!a.feed(report(0, {C(4, 1, 1)}, 10, 5), f));  // orphaned continuation with a contact
}
