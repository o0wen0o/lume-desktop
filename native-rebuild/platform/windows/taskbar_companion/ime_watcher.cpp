#include "platform/windows/taskbar_companion/ime_watcher.h"
#include <imm.h>

namespace lume::platform::windows {
namespace {
using taskbar::companion::ImeReading;
// IMC_* subcommands of WM_IME_CONTROL (imm.h only exposes them for IME authors).
constexpr WPARAM GetConversionMode = 0x0001, GetOpenStatus = 0x0005;
constexpr UINT AnswerTimeoutMs = 80;
constexpr DWORD ActiveIntervalMs = 120, SafetyRefreshMs = 2000;

struct Target { HWND ime = nullptr; HKL layout = nullptr; };
Target ForegroundTarget() {
    Target result;
    const HWND foreground = GetForegroundWindow();
    if (!foreground) return result;
    const DWORD thread = GetWindowThreadProcessId(foreground, nullptr);
    GUITHREADINFO info{}; info.cbSize = sizeof(info);
    const HWND focus = thread && GetGUIThreadInfo(thread, &info) && info.hwndFocus ? info.hwndFocus : foreground;
    result.layout = GetKeyboardLayout(GetWindowThreadProcessId(focus, nullptr));
    result.ime = ImmGetDefaultIMEWnd(focus);
    return result;
}
bool Ask(HWND ime, WPARAM command, LPARAM value, DWORD_PTR& answer) {
    answer = 0;
    return SendMessageTimeoutW(ime, WM_IME_CONTROL, command, value, SMTO_ABORTIFHUNG | SMTO_NORMAL,
                               AnswerTimeoutMs, &answer) != 0;
}
}  // namespace

ImeReading ImeWatcher::Probe() {
    ImeReading reading;
    const auto target = ForegroundTarget();
    if (!target.layout) return reading;
    const auto language = LOWORD(reinterpret_cast<UINT_PTR>(target.layout));
    reading.primaryLanguage = PRIMARYLANGID(language);
    wchar_t name[9]{};
    if (GetLocaleInfoW(MAKELCID(language, SORT_DEFAULT), LOCALE_SISO639LANGNAME2, name, 9) > 1) reading.isoName = name;
    DWORD_PTR open = 0, conversion = 0;
    if (target.ime && Ask(target.ime, GetOpenStatus, 0, open) && Ask(target.ime, GetConversionMode, 0, conversion)) {
        reading.modeKnown = true;
        reading.open = open != 0;
        reading.native = (conversion & IME_CMODE_NATIVE) != 0;
    }
    return reading;
}

bool ImeWatcher::Start(HWND target, UINT message) {
    if (worker_.joinable()) return true;
    target_ = target; message_ = message;
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!wake_) return false;
    stopping_ = false;
    {
        std::lock_guard guard(lock_);
        reading_ = Probe();
    }
    try { worker_ = std::thread([this] { Run(); }); }
    catch (...) { CloseHandle(wake_); wake_ = nullptr; return false; }
    return true;
}
void ImeWatcher::Stop() {
    if (worker_.joinable()) {
        stopping_ = true;
        SetEvent(wake_);
        worker_.join();
    }
    if (wake_) { CloseHandle(wake_); wake_ = nullptr; }
    target_ = nullptr;
}
void ImeWatcher::SetActive(bool active) {
    if (active_.exchange(active) != active && wake_) SetEvent(wake_);
}
ImeReading ImeWatcher::Reading() const {
    std::lock_guard guard(lock_);
    return reading_;
}
void ImeWatcher::Run() {
    HWND lastForeground = nullptr;
    DWORD lastInput = 0;
    ULONGLONG lastProbe = 0;
    while (!stopping_) {
        WaitForSingleObject(wake_, active_ ? ActiveIntervalMs : INFINITE);
        if (stopping_) break;
        if (!active_) continue;
        const HWND foreground = GetForegroundWindow();
        LASTINPUTINFO input{}; input.cbSize = sizeof(input);
        GetLastInputInfo(&input);
        const auto now = GetTickCount64();
        if (foreground == lastForeground && input.dwTime == lastInput && lastProbe && now - lastProbe < SafetyRefreshMs) continue;
        lastForeground = foreground; lastInput = input.dwTime; lastProbe = now;
        const auto next = Probe();
        bool changed = false;
        {
            std::lock_guard guard(lock_);
            if (next != reading_) { reading_ = next; changed = true; }
        }
        if (changed && target_) PostMessageW(target_, message_, 0, 0);
    }
}
}  // namespace lume::platform::windows
