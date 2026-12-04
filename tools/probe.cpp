// pad2tab_probe: device inspection, raw recording/replay and output self-tests for real-device
// verification. Console tool; every command is read-only except the self-tests, which inject
// harmless input (F24, cursor moves restored afterwards) into a window of their own.
#include <windows.h>
#include <windowsx.h>

// clang-format off
#include <hidsdi.h>
#include <hidpi.h>
// clang-format on

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "core/engine.h"
#include "core/frame_assembler.h"
#include "core/mapping.h"
#include "core/stats.h"
#include "platform/crash_guard.h"
#include "platform/hid_touchpad.h"
#include "platform/monitors.h"
#include "platform/output.h"
#include "platform/gesture_guard.h"
#include "platform/shell_settings.h"

#include <objbase.h>
#include "platform/touchpad_settings.h"
#include "platform/win_util.h"

using namespace p2t;

namespace {

// Console output is UTF-8 (SetConsoleOutputCP in wmain).
std::string u8(const std::wstring& w) { return win::narrow(w); }

void printUsage() {
  std::printf(
      "pad2tab_probe <command>\n"
      "  list                       touchpads (HID caps) and monitors\n"
      "  save-preparsed <file>      dump the touchpad's preparsed HID data (for tests)\n"
      "  record <file> [seconds]    record raw touchpad reports (default 20 s) and print stats\n"
      "  replay <file>              assemble a recording into frames and summarise them\n"
      "  mouse-probe [seconds]      show which mouse events the touchpad generates (LL hook + raw mouse)\n"
      "  touchpad-params            show the Windows precision touchpad settings (24H2+)\n"
      "  touchpad-off-test [s]      switch the touchpad pointer off for the session, probe, then restore\n"
      "  shell-cache [max id]       read-only dump of Explorer's settings cache (gesture ids)\n"
      "  gesture-test [s]           switch the system gestures off like Pad2Tab does, then restore\n"
      "  gesture-state [base]       read-only: current gesture settings, backup file, F24 state\n"
      "  crash-test [av|terminate|abort]  gestures off + F24 held, then crash: the crash guard must undo both\n"
      "  wake-test                  thread wake latency: default vs. unthrottled TIME_CRITICAL\n"
      "  order-test                 injected touch vs. key ordering self-test (uses F24)\n"
      "  abs-test                   SendInput absolute coordinate round-trip check (restores cursor)\n");
}

// ---------------------------------------------------------------------------------------------
void cmdList() {
  auto pads = enumerateTouchpads();
  std::printf("Precision touchpads: %zu\n", pads.size());
  for (const auto& p : pads) {
    std::printf("  %s\n    path: %s\n", u8(p.summary()).c_str(), u8(p.path).c_str());
    std::printf("    input report: %u bytes, report id %u, contact count %s (link %u), scan time %s\n",
                p.inputReportBytes, p.touchReportId, p.hasContactCount ? "yes" : "no", p.contactCountLink,
                p.hasScanTime ? "yes" : "no");
    for (uint32_t i = 0; i < p.slotCount; ++i)
      std::printf("    finger slot %u: link collection %u, confidence %s\n", i, p.slots[i].link,
                  p.slots[i].hasConfidence ? "yes" : "no");
  }
  auto mons = enumerateMonitors();
  const PixelRect vd = virtualDesktopRect();
  std::printf("Virtual desktop: %d,%d %dx%d (physical px)\n", vd.left, vd.top, vd.width, vd.height);
  for (size_t i = 0; i < mons.size(); ++i) {
    const auto& m = mons[i];
    std::printf("  [%zu] %s %d,%d %dx%d dpi %u%s\n      %s\n", i, u8(m.name).c_str(), m.rect.left, m.rect.top,
                m.rect.width, m.rect.height, m.dpi, m.primary ? " primary" : "", u8(m.path).c_str());
  }
}

bool firstPad(TouchpadInfo& out) {
  auto pads = enumerateTouchpads();
  if (pads.empty()) {
    std::printf("no precision touchpad found\n");
    return false;
  }
  out = pads.front();
  return true;
}

void cmdSavePreparsed(const wchar_t* file) {
  TouchpadInfo p;
  if (!firstPad(p)) return;
  FILE* f = _wfopen(file, L"wb");
  if (!f) {
    std::printf("cannot open output\n");
    return;
  }
  fwrite(p.preparsed.data(), 1, p.preparsed.size(), f);
  fclose(f);
  std::printf("wrote %zu bytes of preparsed data for %s\n", p.preparsed.size(), u8(p.shortName()).c_str());
}

// ---------------------------------------------------------------------------------------------
// Recording

struct Recorder {
  TouchpadInfo pad;
  FILE* out = nullptr;
  int64_t start = 0;
  FrameAssembler asmb;
  ParsedReport rep;
  Frame frame;
  uint64_t messages = 0, reports = 0, frames = 0, stationaryFrames = 0;
  uint32_t maxContacts = 0, maxReportsPerMsg = 0;
  int64_t lastFrame = 0;
  std::vector<uint32_t> gaps;  // 0.1 us
  Frame prev{};
  std::vector<uint8_t> buf = std::vector<uint8_t>(8192);
};
Recorder* g_rec = nullptr;

LRESULT CALLBACK recProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_INPUT && g_rec) {
    Recorder& r = *g_rec;
    const int64_t now = win::qpcNow();
    UINT size = UINT(r.buf.size());
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l), RID_INPUT, r.buf.data(), &size, sizeof(RAWINPUTHEADER)) !=
        UINT(-1)) {
      const auto* ri = reinterpret_cast<const RAWINPUT*>(r.buf.data());
      if (ri->header.dwType == RIM_TYPEHID && ri->header.hDevice == r.pad.handle) {
        const RAWHID& hid = ri->data.hid;
        ++r.messages;
        r.maxReportsPerMsg = std::max<uint32_t>(r.maxReportsPerMsg, hid.dwCount);
        if (r.out) {
          const uint64_t t = uint64_t(now - r.start);
          fwrite(&t, 8, 1, r.out);
          fwrite(&hid.dwSizeHid, 4, 1, r.out);
          fwrite(&hid.dwCount, 4, 1, r.out);
          fwrite(hid.bRawData, 1, size_t(hid.dwSizeHid) * hid.dwCount, r.out);
        }
        for (DWORD i = 0; i < hid.dwCount; ++i) {
          ++r.reports;
          if (!parseTouchReport(r.pad, hid.bRawData + size_t(i) * hid.dwSizeHid, hid.dwSizeHid, r.rep)) continue;
          if (!r.asmb.feed(r.rep, r.frame)) continue;
          ++r.frames;
          if (r.lastFrame) r.gaps.push_back(uint32_t(win::qpcToUs(now - r.lastFrame) * 10));
          r.lastFrame = now;
          r.maxContacts = std::max(r.maxContacts, r.frame.count);
          bool same = r.frame.count == r.prev.count && r.frame.count > 0;
          for (uint32_t k = 0; same && k < r.frame.count; ++k)
            same = r.frame.contacts[k].x == r.prev.contacts[k].x && r.frame.contacts[k].y == r.prev.contacts[k].y &&
                   r.frame.contacts[k].tip == r.prev.contacts[k].tip;
          if (same) ++r.stationaryFrames;
          r.prev = r.frame;
          std::printf("\r%-110s\r", "");
          std::printf("frame %6llu  scan %5u  n=%u ", (unsigned long long)r.frames, r.frame.scanTime, r.frame.count);
          for (uint32_t k = 0; k < r.frame.count && k < 4; ++k) {
            const auto& c = r.frame.contacts[k];
            std::printf(" [id%u %c%c %4d,%4d]", c.id, c.tip ? 'T' : '-', c.confidence ? 'C' : '-', c.x, c.y);
          }
          std::fflush(stdout);
        }
      }
    }
    return DefWindowProcW(h, m, w, l);
  }
  return DefWindowProcW(h, m, w, l);
}

HWND makeSink(WNDPROC proc, const wchar_t* cls) {
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = cls;
  RegisterClassW(&wc);
  return CreateWindowExW(0, cls, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
}

void pumpFor(DWORD ms) {
  const ULONGLONG end = GetTickCount64() + ms;
  MSG msg;
  while (GetTickCount64() < end) {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
  }
}

void printPercentiles(const char* label, std::vector<uint32_t> v, double div, const char* unit) {
  Percentiles p = percentiles(v);
  std::printf("%s: n=%zu p50 %.2f %s, p95 %.2f %s, p99 %.2f %s, max %.2f %s\n", label, p.n, p.p50 / div, unit,
              p.p95 / div, unit, p.p99 / div, unit, p.max / div, unit);
}

void cmdRecord(const wchar_t* file, int seconds) {
  Recorder r;
  if (!firstPad(r.pad)) return;
  r.out = file ? _wfopen(file, L"wb") : nullptr;
  if (file && !r.out) {
    std::printf("cannot open output\n");
    return;
  }
  if (r.out) {
    const char magic[4] = {'P', '2', 'T', 'R'};
    const uint32_t version = 1, ppSize = uint32_t(r.pad.preparsed.size());
    const uint64_t freq = uint64_t(win::qpcFreq());
    fwrite(magic, 1, 4, r.out);
    fwrite(&version, 4, 1, r.out);
    fwrite(&freq, 8, 1, r.out);
    fwrite(&ppSize, 4, 1, r.out);
    fwrite(r.pad.preparsed.data(), 1, ppSize, r.out);
  }
  g_rec = &r;
  HWND sink = makeSink(recProc, L"P2TProbeRec");
  RAWINPUTDEVICE rid{0x0D, 0x05, RIDEV_INPUTSINK, sink};
  if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
    std::printf("RegisterRawInputDevices failed: %lu\n", GetLastError());
    return;
  }
  std::printf("Recording %s for %d s. Touch the pad: tap, hold still, slide, two hands...\n", u8(r.pad.shortName()).c_str(),
              seconds);
  r.start = win::qpcNow();
  pumpFor(DWORD(seconds) * 1000);
  g_rec = nullptr;
  if (r.out) fclose(r.out);
  std::printf("\n\nmessages %llu, reports %llu (max %u per message), frames %llu, dropped %u, max contacts %u\n",
              (unsigned long long)r.messages, (unsigned long long)r.reports, r.maxReportsPerMsg,
              (unsigned long long)r.frames, r.asmb.droppedFrames(), r.maxContacts);
  std::printf("frames identical to the previous one (stationary contacts still reported): %llu\n",
              (unsigned long long)r.stationaryFrames);
  std::vector<uint32_t> inFrame;
  for (uint32_t g : r.gaps)
    if (g < 500000) inFrame.push_back(g);  // ignore pauses between touches (> 50 ms)
  printPercentiles("frame interval while touching", inFrame, 10000.0, "ms");
}

// ---------------------------------------------------------------------------------------------
// Replay

void cmdReplay(const wchar_t* file) {
  FILE* f = _wfopen(file, L"rb");
  if (!f) {
    std::printf("cannot open recording\n");
    return;
  }
  char magic[4];
  uint32_t version = 0, ppSize = 0;
  uint64_t freq = 0;
  if (fread(magic, 1, 4, f) != 4 || std::string(magic, 4) != "P2TR" || fread(&version, 4, 1, f) != 1 ||
      fread(&freq, 8, 1, f) != 1 || fread(&ppSize, 4, 1, f) != 1 || ppSize > (1 << 20)) {
    std::printf("not a Pad2Tab recording\n");
    fclose(f);
    return;
  }
  TouchpadInfo pad;
  pad.preparsed.resize(ppSize);
  if (fread(pad.preparsed.data(), 1, ppSize, f) != ppSize) {
    fclose(f);
    return;
  }
  std::wstring err;
  if (!analyzePreparsed(pad.preparsed.data(), ppSize, pad, err)) {
    std::printf("descriptor: %s\n", u8(err).c_str());
    fclose(f);
    return;
  }
  std::printf("device: %s\n", u8(pad.summary()).c_str());

  Engine engine;
  OutputBatch b;
  const NormRect aim = fitAspect(pad.widthMm, pad.heightMm, 1.5, 0.35);
  engine.configure(EngineConfig{Mode::Touch, makeMapper(pad.range, aim, PixelRect{0, 0, 2880, 1920})}, b);
  FrameAssembler asmb;
  ParsedReport rep;
  Frame frame;
  uint64_t frames = 0, keyDowns = 0, keyUps = 0, moves = 0;
  std::vector<uint8_t> data;
  for (;;) {
    uint64_t t = 0;
    uint32_t size = 0, count = 0;
    if (fread(&t, 8, 1, f) != 1 || fread(&size, 4, 1, f) != 1 || fread(&count, 4, 1, f) != 1) break;
    data.resize(size_t(size) * count);
    if (fread(data.data(), 1, data.size(), f) != data.size()) break;
    for (uint32_t i = 0; i < count; ++i) {
      if (!parseTouchReport(pad, data.data() + size_t(i) * size, size, rep) || !asmb.feed(rep, frame)) continue;
      ++frames;
      b.clear();
      engine.process(frame, true, b);
      for (uint32_t k = 0; k < b.opCount; ++k) {
        const Op& op = b.ops[k];
        if (op.type == OpType::Move) ++moves;
        if (op.type == OpType::KeyDown) ++keyDowns;
        if (op.type == OpType::KeyUp) ++keyUps;
      }
    }
  }
  fclose(f);
  std::printf("frames %llu (dropped %u): cursor moves %llu, key down %llu, key up %llu\n", (unsigned long long)frames,
              asmb.droppedFrames(), (unsigned long long)moves, (unsigned long long)keyDowns, (unsigned long long)keyUps);
  std::printf("(touch mode with aim box left edge at 35%% of the pad, 3:2 target)\n");
}

// ---------------------------------------------------------------------------------------------
// Mouse probe: which mouse events does the touchpad generate, and can they be told apart from an
// external mouse inside a low-level hook?

struct MpEvent {
  int64_t t;
  uint8_t kind;  // 0 LL move, 1 LL button, 2 LL wheel, 3 raw mouse, 4 touch frame
  uint8_t touching;
  uint32_t flags;
  ULONG_PTR extra;
  HANDLE dev;
  uint32_t srcType, srcOrigin;
  BOOL srcOk;
};

struct MouseProbe {
  TouchpadInfo pad;
  FrameAssembler asmb;
  ParsedReport rep;
  Frame frame;
  uint32_t fingers = 0;
  uint64_t touchFrames = 0;
  std::vector<MpEvent> log;
  std::vector<uint8_t> buf = std::vector<uint8_t>(8192);
  ULONGLONG lastFingerTick = 0;
  bool touching() const { return fingers > 0 || GetTickCount64() - lastFingerTick < 350; }
  void add(const MpEvent& e) {
    if (log.size() < 400000) log.push_back(e);
  }
};
MouseProbe* g_mp = nullptr;

LRESULT CALLBACK mpHook(int code, WPARAM w, LPARAM l) {
  if (code == HC_ACTION && g_mp) {
    const auto* m = reinterpret_cast<const MSLLHOOKSTRUCT*>(l);
    MpEvent e{};
    e.t = win::qpcNow();
    e.kind = w == WM_MOUSEMOVE ? 0 : (w == WM_MOUSEWHEEL || w == WM_MOUSEHWHEEL) ? 2 : 1;
    e.touching = g_mp->touching();
    e.flags = m->flags;
    e.extra = m->dwExtraInfo;
    INPUT_MESSAGE_SOURCE src{};
    e.srcOk = GetCurrentInputMessageSource(&src);
    e.srcType = uint32_t(src.deviceType);
    e.srcOrigin = uint32_t(src.originId);
    g_mp->add(e);
  }
  return CallNextHookEx(nullptr, code, w, l);
}

LRESULT CALLBACK mpProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_INPUT && g_mp) {
    MouseProbe& p = *g_mp;
    const int64_t now = win::qpcNow();
    UINT size = UINT(p.buf.size());
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l), RID_INPUT, p.buf.data(), &size, sizeof(RAWINPUTHEADER)) !=
        UINT(-1)) {
      const auto* ri = reinterpret_cast<const RAWINPUT*>(p.buf.data());
      if (ri->header.dwType == RIM_TYPEMOUSE) {
        MpEvent e{};
        e.t = now;
        e.kind = 3;
        e.touching = p.touching();
        e.dev = ri->header.hDevice;
        e.flags = ri->data.mouse.usFlags;
        e.extra = ri->data.mouse.ulExtraInformation;
        p.add(e);
      } else if (ri->header.dwType == RIM_TYPEHID && ri->header.hDevice == p.pad.handle) {
        const RAWHID& hid = ri->data.hid;
        for (DWORD i = 0; i < hid.dwCount; ++i)
          if (parseTouchReport(p.pad, hid.bRawData + size_t(i) * hid.dwSizeHid, hid.dwSizeHid, p.rep) &&
              p.asmb.feed(p.rep, p.frame)) {
            ++p.touchFrames;
            uint32_t n = 0;
            for (uint32_t k = 0; k < p.frame.count; ++k) n += p.frame.contacts[k].tip ? 1 : 0;
            p.fingers = n;
            p.lastFingerTick = GetTickCount64();
            MpEvent e{};
            e.t = now;
            e.kind = 4;
            e.touching = n > 0;
            p.add(e);
          }
      }
    }
  }
  return DefWindowProcW(h, m, w, l);
}

std::wstring deviceName(HANDLE h) {
  if (!h) return L"(null: precision touchpad, injected or synthesized)";
  UINT chars = 0;
  GetRawInputDeviceInfoW(h, RIDI_DEVICENAME, nullptr, &chars);
  std::wstring s(chars, L'\0');
  if (chars && GetRawInputDeviceInfoW(h, RIDI_DEVICENAME, s.data(), &chars) != UINT(-1)) s.resize(wcslen(s.c_str()));
  return s;
}

void runMouseProbe(MouseProbe& p, int seconds) {
  g_mp = &p;
  HWND sink = makeSink(mpProc, L"P2TProbeMouse");
  RAWINPUTDEVICE rid[2] = {{0x0D, 0x05, RIDEV_INPUTSINK, sink}, {0x01, 0x02, RIDEV_INPUTSINK, sink}};
  RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE));
  HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, mpHook, GetModuleHandleW(nullptr), 0);
  pumpFor(DWORD(seconds) * 1000);
  if (hook) UnhookWindowsHookEx(hook);
  RAWINPUTDEVICE off[2] = {{0x0D, 0x05, RIDEV_REMOVE, nullptr}, {0x01, 0x02, RIDEV_REMOVE, nullptr}};
  RegisterRawInputDevices(off, 2, sizeof(RAWINPUTDEVICE));
  DestroyWindow(sink);
  g_mp = nullptr;
}

void reportMouseProbe(const MouseProbe& p) {
  std::printf("touch frames: %llu\n", (unsigned long long)p.touchFrames);
  // LL hook signatures: (kind, touching, injected flags, extra info, input source) -> count
  struct Key {
    int kind, touching;
    uint32_t flags;
    unsigned long long extra;
    int srcOk;
    uint32_t srcType, srcOrigin;
    bool operator<(const Key& o) const {
      return std::tie(kind, touching, flags, extra, srcOk, srcType, srcOrigin) <
             std::tie(o.kind, o.touching, o.flags, o.extra, o.srcOk, o.srcType, o.srcOrigin);
    }
  };
  std::map<Key, uint64_t> ll;
  std::map<std::pair<HANDLE, int>, uint64_t> raw;
  for (const MpEvent& e : p.log) {
    if (e.kind <= 2)
      ++ll[Key{e.kind, e.touching, e.flags, (unsigned long long)e.extra, e.srcOk ? 1 : 0, e.srcType, e.srcOrigin}];
    else if (e.kind == 3)
      ++raw[{e.dev, e.touching}];
  }
  static const char* kinds[] = {"move", "button", "wheel"};
  std::printf("LL hook events (kind, during touch, flags, dwExtraInfo, input source): count\n");
  for (const auto& [k, n] : ll)
    std::printf("  %-6s %-5s flags 0x%02X extra 0x%llX src %s type 0x%X origin 0x%X : %llu\n", kinds[k.kind],
                k.touching ? "touch" : "idle", k.flags, k.extra, k.srcOk ? "ok" : "fail", k.srcType, k.srcOrigin,
                (unsigned long long)n);
  std::printf("raw mouse events (during touch, device): count\n");
  for (const auto& [k, n] : raw)
    std::printf("  %-5s %llu  %s\n", k.second ? "touch" : "idle", (unsigned long long)n,
                u8(deviceName(k.first)).c_str());

  // Ordering: for each raw mouse event from a null device, distance to the nearest LL move before
  // and after it. If the hook always comes first, a hook decision cannot use the raw device.
  std::vector<double> before, after;
  int64_t lastLl = 0;
  const double usPerTick = 1e6 / double(win::qpcFreq());
  for (size_t i = 0; i < p.log.size(); ++i) {
    const MpEvent& e = p.log[i];
    if (e.kind == 0 && !(e.flags & (LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED))) lastLl = e.t;
    if (e.kind == 3 && e.dev == nullptr) {
      if (lastLl) before.push_back(double(e.t - lastLl) * usPerTick);
      for (size_t j = i + 1; j < p.log.size() && j < i + 50; ++j)
        if (p.log[j].kind == 0) {
          after.push_back(double(p.log[j].t - e.t) * usPerTick);
          break;
        }
    }
  }
  auto med = [](std::vector<double> v) {
    if (v.empty()) return -1.0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
  };
  std::printf("touchpad raw mouse vs LL move: median gap to previous LL move %.0f us (%zu), to next %.0f us (%zu)\n",
              med(before), before.size(), med(after), after.size());
}

void cmdMouseProbe(int seconds) {
  MouseProbe p;
  if (!firstPad(p.pad)) return;
  std::printf("Mouse probe for %d s (nothing is blocked).\n"
              "  1. Slide one finger, tap, two-finger scroll on the touchpad.\n"
              "  2. Then, with no finger on the touchpad, move and click the external mouse (if any).\n",
              seconds);
  runMouseProbe(p, seconds);
  reportMouseProbe(p);
}

// Precision touchpad user settings (Windows 11 24H2+).
TouchpadParamsRaw g_tpRestore{};
bool g_tpNeedsRestore = false;
BOOL WINAPI tpCtrlHandler(DWORD) {
  if (g_tpNeedsRestore) setTouchpadParams(g_tpRestore);
  g_tpNeedsRestore = false;
  return FALSE;
}

void cmdTouchpadParams() {
  TouchpadParamsRaw tp;
  DWORD err = 0;
  if (!getTouchpadParams(tp, &err)) {
    std::printf("SPI_GETTOUCHPADPARAMETERS failed: %s\n", u8(win::errorText(err)).c_str());
    return;
  }
  std::printf("%s\n", u8(describeTouchpadParams(tp)).c_str());
}

// Turns the touchpad's own pointer off for the session, runs the mouse probe, then restores it.
void cmdTouchpadOffTest(int seconds) {
  MouseProbe p;
  if (!firstPad(p.pad)) return;
  DWORD err = 0;
  if (!getTouchpadParams(g_tpRestore, &err)) {
    std::printf("SPI_GETTOUCHPADPARAMETERS failed: %s\n", u8(win::errorText(err)).c_str());
    return;
  }
  std::printf("before:\n%s\n", u8(describeTouchpadParams(g_tpRestore)).c_str());
  g_tpNeedsRestore = true;
  SetConsoleCtrlHandler(tpCtrlHandler, TRUE);
  if (!setTouchpadEnabled(false, &err)) {
    std::printf("SPI_SETTOUCHPADPARAMETERS failed: %s\n", u8(win::errorText(err)).c_str());
    tpCtrlHandler(0);
    return;
  }
  TouchpadParamsRaw now;
  if (getTouchpadParams(now)) std::printf("touchpad switched off:\n%s\n", u8(describeTouchpadParams(now)).c_str());
  std::printf("For %d s: slide, tap and two-finger scroll on the touchpad (the pointer should not move).\n"
              "The touchpad is switched back on automatically afterwards (also on Ctrl+C).\n",
              seconds);
  runMouseProbe(p, seconds);
  tpCtrlHandler(0);
  SetConsoleCtrlHandler(tpCtrlHandler, FALSE);
  if (getTouchpadParams(now)) std::printf("restored:\n%s\n", u8(describeTouchpadParams(now)).c_str());
  reportMouseProbe(p);
  std::printf(p.touchFrames > 0 ? "=> raw touchpad reports still arrive while the touchpad pointer is off\n"
                                : "=> no raw touchpad reports while the touchpad pointer was off\n");
}

// ---------------------------------------------------------------------------------------------
// Explorer's settings cache (read only): which ids hold which values.

void cmdShellCache(int maxId) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  ShellSettingsCache cache;
  const HRESULT hr = cache.open();
  if (FAILED(hr)) {
    std::printf("IImmersiveSettingsCache unavailable: 0x%08lX\n", hr);
    return;
  }
  for (int id = 0; id <= maxId; ++id) {
    DWORD v = 0;
    const HRESULT g = cache.get(id, v);
    if (SUCCEEDED(g))
      std::printf("id 0x%02X = %lu\n", id, v);
    else
      std::printf("id 0x%02X : 0x%08lX\n", id, g);
  }
  cache.close();
  CoUninitialize();
}

// ---------------------------------------------------------------------------------------------
// Gesture guard: switch the system touchpad gestures off for a while, then restore them.

GestureGuard* g_guard = nullptr;
BOOL WINAPI guardCtrlHandler(DWORD) {
  // Runs on its own thread: telling Explorer needs COM there too.
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (g_guard) g_guard->release();
  return FALSE;  // let the default handler end the process
}

void printPtpRegistry() {
  const wchar_t* names[] = {L"TapsEnabled", L"TapAndDrag", L"TwoFingerTapEnabled", L"PanEnabled", L"ZoomEnabled"};
  std::printf("saved settings:");
  for (const wchar_t* n : names) {
    DWORD v = 0, size = sizeof(v);
    const bool ok = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\PrecisionTouchPad",
                                 n, RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS;
    std::printf(ok ? " %s=%lu" : " %s=-", u8(n).c_str(), v);
  }
  std::printf("\n");
}

void printShell(int base) {
  DWORD v[GestureGuard::kRegValues];
  if (!GestureGuard::readShell(base, v)) {
    std::printf("Explorer uses: (unknown)\n");
    return;
  }
  std::printf("Explorer uses (cache ids 0x%02X..):", base);
  for (int k = 0; k < GestureGuard::kRegValues; ++k) std::printf(" %s=%lu", u8(GestureGuard::kRegNames[k]).c_str(), v[k]);
  std::printf("\n");
}

void cmdGestureTest(int seconds) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  std::printf("(close Pad2Tab first: both use %s)\n", u8(gestureBackupPath()).c_str());
  GestureGuard guard(gestureBackupPath());
  if (guard.recover()) std::printf("restored settings left behind by an earlier crash\n");
  GestureGuard::Saved s;
  GestureGuard::readCurrent(s);
  std::printf("before:\n%s\n", u8(GestureGuard::describe(s)).c_str());
  printPtpRegistry();
  g_guard = &guard;
  SetConsoleCtrlHandler(guardCtrlHandler, TRUE);
  std::wstring err;
  if (!guard.engage(kGestureAll, err)) {
    std::printf("engage failed: %s\n", u8(err).c_str());
    return;
  }
  const int base = guard.shellBase();
  if (!err.empty()) std::printf("partly failed: %s\n", u8(err).c_str());
  GestureGuard::readCurrent(s);
  std::printf("\nswitched off:\n%s\n", u8(GestureGuard::describe(s)).c_str());
  printPtpRegistry();
  printShell(base);
  if (seconds > 0) {
    std::printf("\nFor %d s, try on the touchpad: two-finger scroll in a browser, pinch zoom, tap to click,\n"
                "three-finger swipe up/left/right and tap, four-finger swipe. None should do anything.\n"
                "Everything is restored afterwards (also on Ctrl+C).\n",
                seconds);
    for (int i = seconds; i > 0; i -= 5) {
      std::printf("  %d s left\n", i);
      std::fflush(stdout);
      Sleep(DWORD(i >= 5 ? 5000 : i * 1000));
    }
  }
  guard.release();
  SetConsoleCtrlHandler(guardCtrlHandler, FALSE);
  g_guard = nullptr;
  GestureGuard::readCurrent(s);
  std::printf("\nrestored:\n%s\n", u8(GestureGuard::describe(s)).c_str());
  printPtpRegistry();
  printShell(base);
  CoUninitialize();
}

// Read-only: the gesture settings as they are now (to check the result of crash-test).
void cmdGestureState(int base) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  GestureGuard::Saved s;
  GestureGuard::readCurrent(s);
  std::printf("%s\n", u8(GestureGuard::describe(s)).c_str());
  printPtpRegistry();
  printShell(base);
  const bool backup = GetFileAttributesW(gestureBackupPath().c_str()) != INVALID_FILE_ATTRIBUTES;
  std::printf("backup file: %s\n", backup ? "present (settings not restored yet)" : "none");
  std::printf("F24 down for the system: %s\n", (GetAsyncKeyState(VK_F24) & 0x8000) ? "yes" : "no");
  CoUninitialize();
}

// Crash self-test: switches the gestures off and holds F24 down through an OutputExecutor exactly
// like Pad2Tab, then dies abnormally. The crash guard must undo both before the process ends;
// check afterwards with `gesture-state`.
struct CrashCtx {
  OutputExecutor* exec;
  std::wstring backup;
};

void crashCleanup(void* p) {
  auto* c = static_cast<CrashCtx*>(p);
  if (!c) return;
  c->exec->emergencyRelease();
  GestureGuard::recoverBackup(c->backup);
}

void cmdCrashTest(const std::wstring& how) {
  SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);  // no error dialog for this test
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  std::printf("(close Pad2Tab first: both use %s)\n", u8(gestureBackupPath()).c_str());
  static GestureGuard guard(gestureBackupPath());
  static OutputExecutor exec(nullptr);
  static CrashCtx ctx{&exec, gestureBackupPath()};
  if (guard.recover()) std::printf("restored settings left behind by an earlier crash\n");
  std::wstring err;
  if (!guard.engage(kGestureAll, err)) {
    std::printf("engage failed: %s\n", u8(err).c_str());
    return;
  }
  if (!err.empty()) std::printf("partly failed: %s\n", u8(err).c_str());
  exec.setHitKeys(VK_F24, 0);
  OutputBatch b;
  b.keyDown(0);
  exec.execute(b);
  GestureGuard::Saved s;
  GestureGuard::readCurrent(s);
  std::printf("switched off:\n%s\n", u8(GestureGuard::describe(s)).c_str());
  printShell(guard.shellBase());
  std::printf("F24 down for the system: %s\n", (GetAsyncKeyState(VK_F24) & 0x8000) ? "yes" : "no");
  crash::install(crashCleanup, &ctx);
  std::printf("crashing now (%s) ...\n", u8(how).c_str());
  std::fflush(stdout);
  if (how == L"terminate") {
    std::thread([] { throw std::runtime_error("escaped exception"); }).join();
  } else if (how == L"abort") {
    std::abort();
  } else {
    volatile int* bad = nullptr;
    *bad = 1;  // access violation
  }
}

// ---------------------------------------------------------------------------------------------
// Ordering self-test: injected touch UPDATE followed by an injected key.

std::vector<std::pair<int, int>> g_order;  // (kind 0 = pointer x, 1 = keydown), value
LRESULT CALLBACK orderProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_POINTERUPDATE:
    case WM_POINTERDOWN: {
      POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      g_order.push_back({0, pt.x});
      break;
    }
    case WM_KEYDOWN:
      if (w == VK_F24) g_order.push_back({1, 0});
      return 0;
    case WM_KEYUP:
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

POINTER_TOUCH_INFO touchInfo(int x, int y, POINTER_FLAGS f) {
  POINTER_TOUCH_INFO c{};
  c.pointerInfo.pointerType = PT_TOUCH;
  c.pointerInfo.pointerId = 0;
  c.pointerInfo.ptPixelLocation = {x, y};
  c.pointerInfo.pointerFlags = f;
  c.touchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_PRESSURE;
  c.pressure = 512;
  c.rcContact = {x - 2, y - 2, x + 2, y + 2};
  return c;
}

void pumpWindow(DWORD ms) {
  const int64_t end = win::qpcNow() + win::usToQpc(ms * 1000.0);
  MSG msg;
  while (win::qpcNow() < end)
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
}

void cmdOrderTest() {
  if (!InitializeTouchInjection(2, TOUCH_FEEDBACK_NONE)) {
    std::printf("InitializeTouchInjection failed: %lu\n", GetLastError());
    return;
  }
  WNDCLASSW wc{};
  wc.lpfnWndProc = orderProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"P2TOrderTest";
  wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(DKGRAY_BRUSH));
  RegisterClassW(&wc);
  const PixelRect m = enumerateMonitors().empty() ? PixelRect{0, 0, 800, 600} : enumerateMonitors()[0].rect;
  const int x = m.left + 300, y = m.top + 300;
  HWND h = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"Pad2Tab order test", WS_POPUP | WS_VISIBLE, x - 200,
                           y - 150, 400, 300, nullptr, nullptr, wc.hInstance, nullptr);
  const POINTER_FLAGS DOWN = POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
  const POINTER_FLAGS UPD = POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
  // A touch tap activates the window so the keys reach it.
  auto c = touchInfo(x, y, DOWN);
  InjectTouchInput(1, &c);
  c = touchInfo(x, y, UPD);
  InjectTouchInput(1, &c);
  c.pointerInfo.pointerFlags = POINTER_FLAG_UP;
  InjectTouchInput(1, &c);
  pumpWindow(300);
  if (GetForegroundWindow() != h) {
    std::printf("test window did not become foreground; aborting (nothing was typed)\n");
    DestroyWindow(h);
    return;
  }
  INPUT k[2]{};
  k[0].type = INPUT_KEYBOARD;
  k[0].ki.wVk = VK_F24;
  k[0].ki.wScan = WORD(MapVirtualKeyW(VK_F24, MAPVK_VK_TO_VSC));
  k[1] = k[0];
  k[1].ki.dwFlags = KEYEVENTF_KEYUP;
  const double delays[] = {0, 250, 500, 750, 1000, 1500};
  for (double d : delays) {
    if (GetForegroundWindow() != h) break;
    g_order.clear();
    c = touchInfo(x, y, DOWN);
    InjectTouchInput(1, &c);
    pumpWindow(10);
    const int N = 150;
    for (int i = 0; i < N; ++i) {
      const int nx = x + ((i & 1) ? 100 : -100);
      c = touchInfo(nx, y, UPD);
      InjectTouchInput(1, &c);
      const int64_t until = win::qpcNow() + win::usToQpc(d);
      while (win::qpcNow() < until) YieldProcessor();
      SendInput(1, &k[0], sizeof(INPUT));
      SendInput(1, &k[1], sizeof(INPUT));
      pumpWindow(4);
    }
    c.pointerInfo.pointerFlags = POINTER_FLAG_UP;
    InjectTouchInput(1, &c);
    pumpWindow(30);
    int idx = 0, bad = 0, lastX = -1;
    for (auto [kind, v] : g_order) {
      if (kind == 0) {
        lastX = v;
        continue;
      }
      // window-relative client coordinates are screen coordinates for WM_POINTER
      const int want = x + ((idx & 1) ? 100 : -100);
      if (lastX != want) ++bad;
      ++idx;
    }
    std::printf("guard %5.0f us: %d key presses, %d arrived before the touch position they follow\n", d, idx, bad);
  }
  DestroyWindow(h);
}

// ---------------------------------------------------------------------------------------------
void cmdAbsTest() {
  const PixelRect vd = virtualDesktopRect();
  POINT saved;
  GetCursorPos(&saved);
  auto mons = enumerateMonitors();
  int bad = 0, total = 0;
  std::vector<POINT> pts;
  for (const auto& m : mons) {
    const PixelRect& r = m.rect;
    for (int i = 0; i <= 8; ++i)
      for (int j = 0; j <= 4; ++j)
        pts.push_back({r.left + (r.width - 1) * i / 8, r.top + (r.height - 1) * j / 4});
    for (int i = 0; i < 40; ++i) pts.push_back({r.left + i, r.top + i});
  }
  for (POINT p : pts) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = toAbsoluteCoord(p.x, vd.left, vd.width);
    in.mi.dy = toAbsoluteCoord(p.y, vd.top, vd.height);
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &in, sizeof(in));
    Sleep(2);
    POINT got;
    GetCursorPos(&got);
    ++total;
    if (got.x != p.x || got.y != p.y) {
      if (bad < 10) std::printf("  want %ld,%ld got %ld,%ld\n", p.x, p.y, got.x, got.y);
      ++bad;
    }
  }
  SetCursorPos(saved.x, saved.y);
  std::printf("absolute SendInput round trip: %d/%d exact (virtual desktop %dx%d)\n", total - bad, total, vd.width,
              vd.height);
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Wake-up latency of a waiting thread (like the input thread waiting for WM_INPUT), with Windows'
// default power throttling and with it switched off.

struct WakeShared {
  HANDLE ev = nullptr;
  std::atomic<int64_t> sent{0};
  std::vector<double> lat;
  int n = 0;
};

DWORD WINAPI wakeWaiter(void* p) {
  auto* w = static_cast<WakeShared*>(p);
  for (int i = 0; i < w->n; ++i) {
    WaitForSingleObject(w->ev, INFINITE);
    const int64_t now = win::qpcNow();
    w->lat.push_back(win::qpcToUs(now - w->sent.load()));
  }
  return 0;
}

void runWake(const char* label, bool unthrottled) {
  if (unthrottled) {
    PROCESS_POWER_THROTTLING_STATE ps{};
    ps.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    ps.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    ps.StateMask = 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &ps, sizeof(ps));
  }
  WakeShared w;
  w.ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  w.n = 1500;
  w.lat.reserve(w.n);
  HANDLE th = CreateThread(nullptr, 0, wakeWaiter, &w, CREATE_SUSPENDED, nullptr);
  SetThreadPriority(th, unthrottled ? THREAD_PRIORITY_TIME_CRITICAL : THREAD_PRIORITY_HIGHEST);
  if (unthrottled) {
    THREAD_POWER_THROTTLING_STATE ts{};
    ts.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    ts.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
    ts.StateMask = 0;
    SetThreadInformation(th, ThreadPowerThrottling, &ts, sizeof(ts));
  }
  ResumeThread(th);
  HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  for (int i = 0; i < w.n; ++i) {
    LARGE_INTEGER due;
    due.QuadPart = -68000;  // 6.8 ms, like the touchpad's report interval
    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
    WaitForSingleObject(timer, INFINITE);
    w.sent.store(win::qpcNow());
    SetEvent(w.ev);
  }
  WaitForSingleObject(th, 5000);
  CloseHandle(th);
  CloseHandle(timer);
  CloseHandle(w.ev);
  std::sort(w.lat.begin(), w.lat.end());
  auto q = [&](double f) { return w.lat.empty() ? 0.0 : w.lat[std::min(w.lat.size() - 1, size_t(f * w.lat.size()))]; };
  std::printf("%-26s wake latency p50 %6.1f  p95 %6.1f  p99 %7.1f  max %7.1f us  (%zu)\n", label, q(0.5), q(0.95),
              q(0.99), w.lat.empty() ? 0.0 : w.lat.back(), w.lat.size());
}

void cmdWakeTest() {
  std::printf("Background thread woken every 6.8 ms (keep a game or other app in front to see throttling).\n");
  runWake("default (HIGHEST)", false);
  runWake("unthrottled, TIME_CRITICAL", true);
}

int wmain(int argc, wchar_t** argv) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  SetConsoleOutputCP(CP_UTF8);
  if (argc < 2) {
    printUsage();
    return 1;
  }
  const std::wstring cmd = argv[1];
  if (cmd == L"list") {
    cmdList();
  } else if (cmd == L"save-preparsed" && argc >= 3) {
    cmdSavePreparsed(argv[2]);
  } else if (cmd == L"record" && argc >= 3) {
    cmdRecord(argv[2], argc >= 4 ? _wtoi(argv[3]) : 20);
  } else if (cmd == L"replay" && argc >= 3) {
    cmdReplay(argv[2]);
  } else if (cmd == L"mouse-probe") {
    cmdMouseProbe(argc >= 3 ? _wtoi(argv[2]) : 15);
  } else if (cmd == L"touchpad-params") {
    cmdTouchpadParams();
  } else if (cmd == L"touchpad-off-test") {
    cmdTouchpadOffTest(argc >= 3 ? _wtoi(argv[2]) : 15);
  } else if (cmd == L"shell-cache") {
    cmdShellCache(argc >= 3 ? _wtoi(argv[2]) : 40);
  } else if (cmd == L"gesture-test") {
    cmdGestureTest(argc >= 3 ? _wtoi(argv[2]) : 30);
  } else if (cmd == L"gesture-state") {
    cmdGestureState(argc >= 3 ? int(wcstol(argv[2], nullptr, 0)) : 0x0F);
  } else if (cmd == L"crash-test") {
    cmdCrashTest(argc >= 3 ? argv[2] : L"av");
  } else if (cmd == L"order-test") {
    cmdOrderTest();
  } else if (cmd == L"wake-test") {
    cmdWakeTest();
  } else if (cmd == L"abs-test") {
    cmdAbsTest();
  } else {
    printUsage();
    return 1;
  }
  return 0;
}
