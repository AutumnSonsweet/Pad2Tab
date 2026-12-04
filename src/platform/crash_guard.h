// Last-resort cleanup when the process is about to die abnormally: an unhandled SEH exception
// (access violation, stack overflow ...), std::terminate (an exception escaping a thread), abort(),
// a CRT invalid-parameter report or a pure virtual call. The cleanup runs once, on a fresh thread
// with COM initialised (the crashing thread may have no stack left or hold a lock), and the dying
// thread waits for it for at most a few seconds before the process ends as it would have.
// A forced kill (TerminateProcess, "End task") cannot be intercepted by any code in the process;
// the startup recovery covers that case.
#pragma once

namespace p2t::crash {

using Cleanup = void (*)(void* ctx);

// Install the handlers and set the cleanup; install(nullptr, nullptr) clears it (the handlers stay).
void install(Cleanup fn, void* ctx);

}  // namespace p2t::crash
