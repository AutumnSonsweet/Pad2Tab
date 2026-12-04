#include "platform/crash_guard.h"

#include <windows.h>
#include <objbase.h>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <stdlib.h>

namespace p2t::crash {

namespace {

std::atomic<Cleanup> g_fn{nullptr};
std::atomic<void*> g_ctx{nullptr};
std::atomic<bool> g_ran{false};
constexpr DWORD kWaitMs = 4000;

DWORD WINAPI runner(void*) {
  const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (Cleanup fn = g_fn.load()) fn(g_ctx.load());
  if (SUCCEEDED(hr)) CoUninitialize();
  return 0;
}

void runOnce() {
  if (g_ran.exchange(true)) return;
  if (!g_fn.load()) return;
  HANDLE t = CreateThread(nullptr, 256 * 1024, runner, nullptr, 0, nullptr);
  if (!t) return;
  WaitForSingleObject(t, kWaitMs);
  CloseHandle(t);
}

LONG WINAPI onUnhandled(EXCEPTION_POINTERS*) {
  runOnce();
  return EXCEPTION_CONTINUE_SEARCH;  // the usual crash handling (error reporting) follows
}

void onTerminate() {
  runOnce();
  std::abort();
}

void onAbortSignal(int) {
  runOnce();  // abort() continues with the default termination afterwards
}

void onInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) {
  runOnce();
  TerminateProcess(GetCurrentProcess(), 3);
}

void onPureCall() {
  runOnce();
  TerminateProcess(GetCurrentProcess(), 3);
}

}  // namespace

void install(Cleanup fn, void* ctx) {
  g_ctx.store(ctx);
  g_fn.store(fn);
  static bool installed = false;
  if (installed) return;
  installed = true;
  SetUnhandledExceptionFilter(onUnhandled);
  std::set_terminate(onTerminate);
  std::signal(SIGABRT, onAbortSignal);
  _set_invalid_parameter_handler(onInvalidParameter);
  _set_purecall_handler(onPureCall);
}

}  // namespace p2t::crash
