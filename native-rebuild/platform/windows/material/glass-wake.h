#pragma once

#include <windows.h>
#include "../lume_window_ids.h"
#include <algorithm>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace lume_glass {

class WakeSignal {
  HANDLE event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
public:
  WakeSignal() { if (!event_) throw std::runtime_error("Cannot create glass wake event"); }
  ~WakeSignal() { CloseHandle(event_); }
  WakeSignal(const WakeSignal&) = delete;
  WakeSignal& operator=(const WakeSignal&) = delete;
  HANDLE Handle() const { return event_; }
  void Notify() const { SetEvent(event_); }
};

// A layer owns its subscription. A capture callback owns only this fanout, so
// callbacks cannot retain a scene or touch a destroyed capture/window object.
class FrameNotifications {
public:
  struct Subscription { std::shared_ptr<WakeSignal> signal; };
private:
  std::mutex mutex_;
  std::vector<std::weak_ptr<Subscription>> subscribers_;
public:
  std::shared_ptr<Subscription> Subscribe(const std::shared_ptr<WakeSignal>& signal) {
    auto subscription = std::make_shared<Subscription>();
    subscription->signal = signal;
    std::lock_guard<std::mutex> lock(mutex_);
    subscribers_.erase(std::remove_if(subscribers_.begin(), subscribers_.end(),
        [](const auto& subscriber) { return subscriber.expired(); }), subscribers_.end());
    subscribers_.push_back(subscription);
    return subscription;
  }
  void Notify() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = subscribers_.begin(); it != subscribers_.end();) {
      if (auto subscription = it->lock()) { subscription->signal->Notify(); ++it; }
      else it = subscribers_.erase(it);
    }
  }
};

// One out-of-context hook serves every scene in the process. The system wakes
// a hooking thread for each event in the range, cursor moves included, before
// any filter runs. A hook per glass thread multiplied that cost by the number
// of surfaces and made every scene render again on each mouse move.
class WindowEvents {
  struct Hub {
    std::mutex lifecycle;  // held across start and stop
    std::mutex mutex;      // guards signals
    std::vector<std::shared_ptr<WakeSignal>> signals;
    std::thread thread;
    HANDLE stop = nullptr;
    size_t users = 0;
    bool available = false;
  };
  // Never destroyed: a joinable thread must not reach a static destructor at
  // process exit. The last subscriber always joins the thread.
  static Hub& Shared() { static Hub* hub = new Hub; return *hub; }
  static void Run(Hub* hub, HANDLE ready) {
    MSG message{};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    const HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
        OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    hub->available = hook != nullptr;
    SetEvent(ready);
    if (!hook) return;
    while (MsgWaitForMultipleObjectsEx(1, &hub->stop, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 + 1)
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    UnhookWinEvent(hook);
  }
  static void Start(Hub& hub) {
    hub.stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (hub.stop && ready) {
      try {
        hub.thread = std::thread(Run, &hub, ready);
        WaitForSingleObject(ready, INFINITE);
      } catch (...) {}
    }
    if (ready) CloseHandle(ready);
  }
  static void Stop(Hub& hub) {
    if (hub.stop) SetEvent(hub.stop);
    if (hub.thread.joinable()) hub.thread.join();
    if (hub.stop) CloseHandle(hub.stop);
    hub.stop = nullptr;
    hub.available = false;
  }
  static bool IsDesktopIconWindow(HWND window) {
    for (HWND current = window; current; current = GetParent(current)) {
      wchar_t name[64]{};
      GetClassNameW(current, name, ARRAYSIZE(name));
      if (wcscmp(name, L"SHELLDLL_DefView") == 0 ||
          wcscmp(name, L"SysListView32") == 0 ||
          wcscmp(name, L"Progman") == 0 || wcscmp(name, L"WorkerW") == 0)
        return true;
    }
    return false;
  }
  std::shared_ptr<WakeSignal> signal_;
  bool available_ = false;
  static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object,
      LONG child, DWORD, DWORD) {
    if (event != EVENT_OBJECT_CREATE && event != EVENT_OBJECT_DESTROY &&
        event != EVENT_OBJECT_SHOW && event != EVENT_OBJECT_HIDE &&
        event != EVENT_OBJECT_REORDER && event != EVENT_OBJECT_LOCATIONCHANGE) return;
    const bool wholeWindowEvent = object == OBJID_WINDOW && child == CHILDID_SELF;
    const bool desktopIconEvent = object == OBJID_CLIENT && IsDesktopIconWindow(window);
    if (!wholeWindowEvent && !desktopIconEvent) return;
    if (window && GetPropW(window, lume::window_ids::GlassSurfaceOwnerProp)) return;
    auto& hub = Shared();
    std::lock_guard<std::mutex> lock(hub.mutex);
    for (const auto& signal : hub.signals) signal->Notify();
  }
public:
  explicit WindowEvents(std::shared_ptr<WakeSignal> signal) : signal_(std::move(signal)) {
    auto& hub = Shared();
    std::lock_guard<std::mutex> lifecycle(hub.lifecycle);
    if (hub.users++ == 0) Start(hub);
    available_ = hub.available;
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.signals.push_back(signal_);
  }
  ~WindowEvents() {
    auto& hub = Shared();
    std::lock_guard<std::mutex> lifecycle(hub.lifecycle);
    {
      std::lock_guard<std::mutex> lock(hub.mutex);
      const auto it = std::find(hub.signals.begin(), hub.signals.end(), signal_);
      if (it != hub.signals.end()) hub.signals.erase(it);
    }
    if (--hub.users == 0) Stop(hub);
  }
  WindowEvents(const WindowEvents&) = delete;
  WindowEvents& operator=(const WindowEvents&) = delete;
  bool Available() const { return available_; }
};

}  // namespace lume_glass
