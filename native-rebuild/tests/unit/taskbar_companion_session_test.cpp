// Drives the real companion windows on the current desktop: the indicator
// square, the corner sensors and the clock capsule. No settings file is used.
#include "apps/shell/taskbar_companion_session.h"
#include "vendor/nlohmann/json.hpp"
#include <objbase.h>
#include <cstdlib>
#include <iostream>

namespace {
void Check(bool ok, const char* what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; std::exit(1); } }
void Pump(DWORD milliseconds) {
    const auto until = GetTickCount64() + milliseconds;
    while (GetTickCount64() < until) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
}
// The state message is ASCII JSON widened character by character.
// Only this process's windows: an installed Lume may run its own companions.
HWND OwnWindow(const wchar_t* className) {
    struct Search { const wchar_t* name; HWND found; } search{className, nullptr};
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(data);
        DWORD process = 0; GetWindowThreadProcessId(window, &process);
        wchar_t name[64]{};
        if (process == GetCurrentProcessId() && GetClassNameW(window, name, 64) && !wcscmp(name, search.name)) {
            search.found = window; return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}
nlohmann::json State(const std::wstring& text) {
    std::string bytes;
    for (const wchar_t c : text) bytes.push_back(static_cast<char>(c));
    return nlohmann::json::parse(bytes);
}
}  // namespace
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    using lume::ui::PageCommand;
    lume::shell::TaskbarCompanionSession session(GetModuleHandleW(nullptr), "");
    auto state = State(session.State());
    Check(state["type"] == "taskbar-companion-state" && state["loadStatus"] == "fresh" &&
          !state["cornerClock"] && !state["imeIndicator"], "defaults are off");
    session.Restore();
    Check(!session.Running() && !session.ImeIndicatorHandle(), "nothing runs while both are off");
    Check(!session.HandlePage(PageCommand::TaskbarEnable), "taskbar commands are not handled here");

    auto reply = session.HandlePage(PageCommand::TaskbarImeIndicatorOn);
    Check(reply.has_value(), "indicator command handled");
    state = State(*reply);
    Check(state["imeIndicator"] && state["imeIndicatorRunning"] && state["saved"] && state["error"] == "", "indicator on");
    const HWND indicator = session.ImeIndicatorHandle();
    Pump(300);
    Check(indicator && IsWindowVisible(indicator), "indicator is visible");
    Check((GetWindowLongPtrW(indicator, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0, "indicator never takes focus");
    RECT bounds{}; GetWindowRect(indicator, &bounds);
    MONITORINFO info{}; info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &info);
    Check(bounds.right <= info.rcWork.right && info.rcWork.right - bounds.right <= 16 &&
          bounds.top >= info.rcWork.top && bounds.bottom <= info.rcWork.bottom, "indicator sits on the right work-area edge");

    state = State(*session.HandlePage(PageCommand::TaskbarCornerClockOn));
    Check(state["cornerClock"] && state["cornerClockRunning"], "corner clock on");
    session.SummonCornerClock(true);
    Pump(700);
    const HWND capsule = OwnWindow(L"LumeCornerClock");
    Check(capsule && IsWindowVisible(capsule), "summoned capsule is shown");
    state = State(*session.HandlePage(PageCommand::TaskbarCornerClockSecondsOn));
    Check(state["cornerClockSeconds"] && state["cornerClockRunning"], "seconds can be shown");
    Pump(1100);
    Check(IsWindowVisible(capsule), "the seconds setting keeps the capsule open");
    session.ExpandCornerClock(true);
    Pump(700);
    Check(session.CornerClockExpanded() && IsWindowVisible(capsule), "the capsule opens the calendar");
    session.ExpandCornerClock(false);
    Pump(500);
    Check(!session.CornerClockExpanded() && IsWindowVisible(capsule), "folding the calendar keeps the capsule");
    state = State(*session.HandlePage(PageCommand::TaskbarCornerClockSecondsOff));
    Check(!state["cornerClockSeconds"], "seconds can be hidden again");
    session.SummonCornerClock(false);
    Pump(900);
    Check(!IsWindowVisible(capsule), "capsule retracts and hides");

    state = State(*session.HandlePage(PageCommand::TaskbarImeIndicatorOff));
    Check(!state["imeIndicator"] && !state["imeIndicatorRunning"] && !IsWindow(indicator), "indicator off destroys it");
    state = State(*session.HandlePage(PageCommand::TaskbarCornerClockOff));
    Check(!state["cornerClockRunning"] && !OwnWindow(L"LumeCornerClock") &&
          !OwnWindow(L"LumeCornerClockSensor"), "corner clock off removes the capsule and sensors");
    Check(!session.Running(), "nothing left running");
    session.Shutdown();
    CoUninitialize();
    std::cout << "taskbar companion session tests passed\n";
    return 0;
}
