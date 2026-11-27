#include "platform/windows/material/glass-wake.h"
#include <windows.h>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

// WindowEvents shares one process-wide hook thread across every glass scene.
// These cases pin its fan-out and its start/stop by subscriber count.
namespace {
using lume_glass::WakeSignal;
using lume_glass::WindowEvents;

void Check(bool ok, const char* reason) {
    if (!ok) { std::cerr << "FAIL: " << reason << '\n'; std::exit(1); }
}

struct Window {
    HWND value = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"glass wake probe",
        WS_POPUP | WS_VISIBLE, 40, 40, 32, 32, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    int step = 0;
    ~Window() { if (value) DestroyWindow(value); }
    // A whole-window location change, one of the events the hook forwards.
    void Move() {
        ++step;
        SetWindowPos(value, nullptr, 40 + step % 8, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
};

bool Signalled(const std::shared_ptr<WakeSignal>& signal, DWORD timeout) {
    return WaitForSingleObject(signal->Handle(), timeout) == WAIT_OBJECT_0;
}

// Moves the window until the signal fires: the hook thread may still be
// subscribing to events when the first move happens.
bool Woken(Window& window, const std::shared_ptr<WakeSignal>& signal) {
    for (int attempt = 0; attempt < 20; ++attempt) {
        window.Move();
        if (Signalled(signal, 100)) return true;
    }
    return false;
}
}  // namespace

int main() {
    Window window;
    Check(window.value != nullptr, "probe window created");

    const auto a = std::make_shared<WakeSignal>();
    const auto b = std::make_shared<WakeSignal>();
    {
        WindowEvents first(a);
        {
            WindowEvents second(b);
            Check(first.Available() && second.Available(), "the shared hook is installed for both scenes");
            Check(Woken(window, a), "a window event wakes the first scene");
            Check(Woken(window, b), "the same hook wakes the second scene");
        }
        // Events delivered before the second scene left may have set its signal.
        ResetEvent(b->Handle());
        ResetEvent(a->Handle());
        Check(Woken(window, a), "the remaining scene is still woken after another unsubscribes");
        Check(!Signalled(b, 300), "an unsubscribed scene is never woken again");
    }

    // The last subscriber stopped the hook thread; a new one starts it again.
    const auto c = std::make_shared<WakeSignal>();
    {
        WindowEvents again(c);
        Check(again.Available(), "the hook restarts after every scene left");
        Check(Woken(window, c), "the restarted hook wakes its scene");
    }

    // Scenes start and stop on their own threads. Subscribing and leaving
    // concurrently, while events arrive, must neither deadlock nor crash.
    std::atomic<bool> moving{true};
    std::thread mover([&] {
        Window busy;
        while (moving.load()) { busy.Move(); Sleep(1); }
    });
    std::vector<std::thread> scenes;
    for (int thread = 0; thread < 4; ++thread) {
        scenes.emplace_back([] {
            for (int round = 0; round < 25; ++round) {
                const auto signal = std::make_shared<WakeSignal>();
                WindowEvents events(signal);
                Check(events.Available(), "concurrent subscription has the hook");
                Sleep(round % 3);
            }
        });
    }
    for (auto& scene : scenes) scene.join();
    moving.store(false);
    mover.join();

    const auto d = std::make_shared<WakeSignal>();
    {
        WindowEvents last(d);
        Check(Woken(window, d), "the hook still works after concurrent churn");
    }
    std::cout << "glass wake hub passed\n";
    return 0;
}
