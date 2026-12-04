// Pad2Tab entry point: single instance, message loop.
#include <windows.h>
#include <shellapi.h>

#include <cwchar>
#include <string>

#include "app/main_window.h"
#include "platform/win_util.h"

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
  // The manifest declares per-monitor v2 awareness; this call covers manifest-less builds.
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  // Pad2Tab.exe --render-ui out.png [--size WxH] [--dpi N] [--dark|--light] [--aim|--touch]
  //             [--enabled] [--demo] [--defaults] [--gestures] [--lang zh|en]: draw the panel into a PNG and exit
//             (no window, no input).
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv && argc >= 3 && wcscmp(argv[1], L"--render-ui") == 0) {
    p2t::MainWindow::Offscreen o;
    o.png = argv[2];
    for (int i = 3; i < argc; ++i) {
      const std::wstring a = argv[i];
      if (a == L"--size" && i + 1 < argc) swscanf(argv[++i], L"%dx%d", &o.width, &o.height);
      else if (a == L"--dpi" && i + 1 < argc) o.dpi = UINT(_wtoi(argv[++i]));
      else if (a == L"--dark") o.dark = 1;
      else if (a == L"--light") o.dark = 0;
      else if (a == L"--aim") o.mode = 0;
      else if (a == L"--touch") o.mode = 1;
      else if (a == L"--enabled") o.enabled = true;
      else if (a == L"--demo") o.demo = true;
      else if (a == L"--gestures") o.gestures = true;
      else if (a == L"--defaults") o.defaults = true;
      else if (a == L"--lang" && i + 1 < argc) o.lang = wcscmp(argv[++i], L"zh") == 0 ? 0 : 1;
    }
    LocalFree(argv);
    bool ok = false;
    {
      p2t::MainWindow window;  // destroyed before COM shuts down
      ok = window.renderOffscreen(inst, o);
    }
    CoUninitialize();
    return ok ? 0 : 1;
  }
  if (argv) LocalFree(argv);
  p2t::win::disableProcessThrottling();

  HANDLE instanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\Pad2Tab.SingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    // Two instances would both inject input: bring the running one to the front instead.
    if (HWND w = FindWindowW(L"Pad2TabMain", nullptr)) {
      ShowWindow(w, SW_RESTORE);
      SetForegroundWindow(w);
    }
    return 0;
  }

  int code = 0;
  {
    p2t::MainWindow window;  // destroyed before COM shuts down
    if (!window.create(inst, show)) {
      code = 1;
    } else {
      MSG msg;
      while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
    }
  }
  if (instanceMutex) CloseHandle(instanceMutex);
  CoUninitialize();
  return code;
}
