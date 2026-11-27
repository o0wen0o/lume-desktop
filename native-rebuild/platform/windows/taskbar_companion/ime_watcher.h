#pragma once
#include "core/taskbar/ime_label.h"
#include <windows.h>
#include <atomic>
#include <mutex>
#include <thread>

namespace lume::platform::windows {
// Reads the foreground window's keyboard layout and IME conversion mode on a
// worker thread. Windows raises no cross-process event for an IME mode switch,
// so the worker wakes every 120 ms while active, but only queries the target
// IME window (a cross-process SendMessageTimeout) after new user input or a
// foreground change, plus a slow 2 s safety refresh. Paused, it queries nothing.
class ImeWatcher final {
public:
    ImeWatcher() = default;
    ~ImeWatcher() { Stop(); }
    ImeWatcher(const ImeWatcher&) = delete;
    ImeWatcher& operator=(const ImeWatcher&) = delete;
    // Posts `message` to `target` whenever the reading changes.
    bool Start(HWND target, UINT message);
    void Stop();
    void SetActive(bool);
    taskbar::companion::ImeReading Reading() const;
    // One synchronous probe; exposed for tests and the first paint.
    static taskbar::companion::ImeReading Probe();
private:
    void Run();
    HWND target_ = nullptr;
    UINT message_ = 0;
    HANDLE wake_ = nullptr;
    std::thread worker_;
    std::atomic_bool stopping_{false}, active_{true};
    mutable std::mutex lock_;
    taskbar::companion::ImeReading reading_;
};
}  // namespace lume::platform::windows
