#include "platform/windows/taskbar_companion/corner_clock_window.h"
#include "platform/windows/display_monitors.h"
#include "platform/windows/widget_ui/window_layer_policy.h"
#include <shellscalingapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace lume::platform::windows {
namespace {
constexpr wchar_t SensorClass[] = L"LumeCornerClockSensor";
constexpr wchar_t CapsuleClass[] = L"LumeCornerClock";
constexpr UINT_PTR DwellTimer = 1, FrameTimer = 2, WatchTimer = 3, CalendarTimer = 4;
constexpr UINT DwellMs = 90, FrameMs = 15, WatchMs = 60, LeaveMs = 300, ExpandedLeaveMs = 700;
// Geometry in DIP. The capsule shows the time row; the open panel adds the
// island calendar card (300 x 144) below it. The window leaves room for the
// springs' overshoot; its transparent pixels let clicks through.
constexpr float CapsuleHeight = 64, MinuteWidth = 232, SecondWidth = 276;
constexpr float CardPad = 18, PanelWidth = CardPad * 2 + IslandCalendar::DefaultWidth;
constexpr float PanelHeight = CapsuleHeight + IslandCalendar::ModuleHeight + CardPad, PanelRadius = 28;
constexpr float WindowWidth = PanelWidth + 24, WindowHeight = PanelHeight + 12;
constexpr float EdgeInset = 4, CornerMargin = 12;
constexpr int SensorPx = 2, CornerZonePx = 6, KeepZonePx = 16;
// Hits outside the calendar module's ids.
constexpr int ExpandHit = 1, FoldHit = 2;

UINT MonitorDpi(const RECT& monitor) {
    const POINT center{(monitor.left + monitor.right) / 2, (monitor.top + monitor.bottom) / 2};
    UINT x = 96, y = 96;
    if (FAILED(GetDpiForMonitor(MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &x, &y))) return 96;
    return x ? x : 96;
}
int Px(float dip, UINT dpi) { return static_cast<int>(std::lround(dip * dpi / 96.f)); }
// Only an outer corner pins the pointer; a corner shared with a neighbouring
// display is merely crossed on the way to it.
bool OuterCorner(const RECT& monitor) {
    return !MonitorFromPoint({monitor.right, monitor.bottom - 1}, MONITOR_DEFAULTTONULL) &&
           !MonitorFromPoint({monitor.right - 1, monitor.bottom}, MONITOR_DEFAULTTONULL) &&
           !MonitorFromPoint({monitor.right, monitor.bottom}, MONITOR_DEFAULTTONULL);
}
bool NearCorner(POINT cursor, const RECT& monitor, int zone) {
    return cursor.x >= monitor.right - zone && cursor.x < monitor.right &&
           cursor.y >= monitor.bottom - zone && cursor.y < monitor.bottom;
}
bool Animations() {
    BOOL animation = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animation, 0);
    return animation != FALSE;
}
calendar::Date Today() {
    SYSTEMTIME now{}; GetLocalTime(&now);
    return {now.wYear, now.wMonth, now.wDay};
}
bool Contains(const WidgetRect& r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height; }
}  // namespace

CornerClockWindow::CornerClockWindow(HINSTANCE instance) : instance_(instance) {
    calendar_.startMotion = [this] {
        if (!capsule_ || !Animations()) return false;
        SetTimer(capsule_, CalendarTimer, FrameMs, nullptr);
        return true;
    };
    calendar_.repaint = [this] { if (capsule_ && IsWindowVisible(capsule_)) Paint(); };
}
CornerClockWindow::~CornerClockWindow() { Stop(); }

bool CornerClockWindow::Start() {
    if (capsule_) return true;
    WNDCLASSEXW sensor{}; sensor.cbSize = sizeof(sensor); sensor.hInstance = instance_;
    sensor.lpfnWndProc = SensorProc; sensor.hCursor = LoadCursorW(nullptr, IDC_ARROW); sensor.lpszClassName = SensorClass;
    if (!RegisterClassExW(&sensor) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    WNDCLASSEXW capsule{}; capsule.cbSize = sizeof(capsule); capsule.hInstance = instance_;
    capsule.lpfnWndProc = CapsuleProc; capsule.hCursor = LoadCursorW(nullptr, IDC_HAND); capsule.lpszClassName = CapsuleClass;
    if (!RegisterClassExW(&capsule) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    capsule_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, CapsuleClass,
                               L"Lume Corner Clock", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance_, this);
    if (!capsule_) return false;
    if (!window_layer::Register(capsule_, window_layer::Kind::Island, nullptr, true, true)) { Stop(); return false; }
    BuildSensors();
    return true;
}
void CornerClockWindow::Stop() {
    DestroySensors();
    if (capsule_) {
        const HWND closing = capsule_;
        capsule_ = nullptr;
        DestroyWindow(closing);
    }
    surface_.Release();
    value_ = velocity_ = target_ = 0;
    expand_ = expandVelocity_ = expandTarget_ = 0;
    leftAt_ = 0; shownMinute_ = shownSecond_ = 0xffff;
    hover_ = pressed_ = -1; tracking_ = false;
}
void CornerClockWindow::SetEnglish(bool english) {
    if (english_ == english) return;
    english_ = english;
    if (capsule_ && IsWindowVisible(capsule_)) Paint();
}
void CornerClockWindow::SetSeconds(bool seconds) {
    if (seconds_ == seconds) return;
    seconds_ = seconds;
    if (capsule_ && IsWindowVisible(capsule_)) Paint();
}
void CornerClockWindow::Summon(bool open) {
    if (!capsule_) return;
    if (!open) { Close(); return; }
    pinned_ = true;
    MONITORINFO info{}; info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &info);
    for (std::size_t i = 0; i < sensors_.size(); ++i)
        if (EqualRect(&sensors_[i].monitor, &info.rcMonitor)) { Open(i); return; }
    if (!sensors_.empty()) Open(0);
}
void CornerClockWindow::Expand(bool open) {
    if (!capsule_ || target_ == 0) return;
    const float next = open ? 1.f : 0.f;
    if (expandTarget_ == next) return;
    if (open) calendar_.Reset(Today());
    expandTarget_ = next;
    leftAt_ = 0;
    Arm();
}
void CornerClockWindow::BuildSensors() {
    DestroySensors();
    for (const auto& monitor : ConnectedDisplayMonitors()) {
        if (!OuterCorner(monitor.bounds)) continue;
        const HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
            SensorClass, L"", WS_POPUP, monitor.bounds.right - SensorPx, monitor.bounds.bottom - SensorPx,
            SensorPx, SensorPx, nullptr, nullptr, instance_, this);
        if (!window) continue;
        // Practically invisible, but still hit-tested: alpha 0 would not be.
        SetLayeredWindowAttributes(window, 0, 1, LWA_ALPHA);
        if (!window_layer::Register(window, window_layer::Kind::Island, nullptr, true, true)) { DestroyWindow(window); continue; }
        sensors_.push_back({window, monitor.bounds, monitor.work});
        ShowWindow(window, SW_SHOWNOACTIVATE);
        SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (active_ >= sensors_.size()) { active_ = 0; if (capsule_ && target_ > 0) Close(); }
}
void CornerClockWindow::DestroySensors() {
    for (const auto& sensor : sensors_) DestroyWindow(sensor.window);
    sensors_.clear();
    if (capsule_) KillTimer(capsule_, DwellTimer);
}
void CornerClockWindow::Touch(std::size_t sensor) {
    if (!capsule_ || sensor >= sensors_.size()) return;
    if (target_ > 0 && active_ == sensor) { leftAt_ = 0; pinned_ = false; return; }
    touched_ = sensor;
    SetTimer(capsule_, DwellTimer, DwellMs, nullptr);
}
void CornerClockWindow::Open(std::size_t sensor) {
    if (!capsule_ || sensor >= sensors_.size()) return;
    const bool moved = active_ != sensor || !IsWindowVisible(capsule_);
    active_ = sensor;
    if (moved) {
        const auto& work = sensors_[sensor].work;
        dpi_ = MonitorDpi(sensors_[sensor].monitor);
        origin_ = {work.right - Px(CornerMargin + WindowWidth - EdgeInset, dpi_),
                   work.bottom - Px(CornerMargin + WindowHeight - EdgeInset, dpi_)};
    }
    target_ = 1; leftAt_ = 0;
    Paint();
    if (!IsWindowVisible(capsule_)) {
        ShowWindow(capsule_, SW_SHOWNOACTIVATE);
        SetWindowPos(capsule_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    Arm();
    SetTimer(capsule_, WatchTimer, WatchMs, nullptr);
}
void CornerClockWindow::Close() {
    if (!capsule_ || target_ == 0) return;
    target_ = 0; expandTarget_ = 0; pinned_ = false;
    KillTimer(capsule_, WatchTimer);
    Arm();
}
void CornerClockWindow::Arm() {
    if (!capsule_) return;
    lastStep_ = GetTickCount64();
    SetTimer(capsule_, FrameTimer, FrameMs, nullptr);
}
CornerClockWindow::Geometry CornerClockWindow::Layout(float open, float expand) const {
    const float s = std::max(0.f, open), e = std::max(0.f, expand);
    const float capsuleWidth = seconds_ ? SecondWidth : MinuteWidth;
    const float capsuleHeight = CapsuleHeight * (.55f + .45f * s);
    const float capsule = std::max(capsuleHeight, capsuleHeight + (capsuleWidth - CapsuleHeight) * s);
    const float width = capsule + (PanelWidth - capsuleWidth) * e, height = capsuleHeight + (PanelHeight - CapsuleHeight) * e;
    const float right = WindowWidth - EdgeInset, bottom = WindowHeight - EdgeInset;
    const float radius = std::min(height / 2, capsuleHeight / 2 + (PanelRadius - capsuleHeight / 2) * std::min(e, 1.f));
    // Anchored at the corner: the capsule grows up and to the left out of it.
    return {{right - width, bottom - height, width, height}, radius,
            right - (capsuleWidth + (PanelWidth - capsuleWidth) * e), e};
}
bool CornerClockWindow::PointerInside() const {
    if (active_ >= sensors_.size()) return false;
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return false;
    if (NearCorner(cursor, sensors_[active_].monitor, CornerZonePx)) return true;
    const auto shape = Layout(1, expandTarget_ > 0 ? 1.f : std::max(0.f, expand_)).body;
    const int keep = Px(static_cast<float>(KeepZonePx), dpi_);
    const RECT body{origin_.x + Px(shape.x, dpi_) - keep, origin_.y + Px(shape.y, dpi_) - keep,
                    origin_.x + Px(shape.x + shape.width, dpi_) + keep, origin_.y + Px(shape.y + shape.height, dpi_) + keep};
    return PtInRect(&body, cursor) != FALSE;
}
// Damped springs with a slight overshoot when opening, like the island.
void CornerClockWindow::Step() {
    const auto now = GetTickCount64();
    float dt = std::min<float>(static_cast<float>(now - lastStep_), 50.f) / 1000.f;
    lastStep_ = now;
    const bool animate = Animations();
    const auto spring = [&](float& x, float& v, float target, bool opening) {
        if (!animate) { x = target; v = 0; return; }
        const float stiffness = opening ? 260.f : 340.f, damping = opening ? 22.f : 38.f;
        for (float left = dt; left > 0; left -= .004f) {
            const float h = std::min(left, .004f);
            v += (-stiffness * (x - target) - damping * v) * h;
            x += v * h;
        }
        if (target == 0 && x < 0) { x = 0; v = 0; }
        if (std::abs(x - target) < .002f && std::abs(v) < .02f) { x = target; v = 0; }
    };
    spring(value_, velocity_, target_, target_ > 0);
    spring(expand_, expandVelocity_, expandTarget_, expandTarget_ > 0);
    const bool settled = value_ == target_ && velocity_ == 0 && expand_ == expandTarget_ && expandVelocity_ == 0;
    if (settled) {
        KillTimer(capsule_, FrameTimer);
        if (target_ == 0) {
            ShowWindow(capsule_, SW_HIDE);
            hover_ = pressed_ = -1;
            return;
        }
    }
    Paint();
}
void CornerClockWindow::Paint() {
    if (!capsule_ || !canvas_.Begin(WindowWidth, WindowHeight, dpi_)) return;
    hits_.clear();
    const auto shape = Layout(value_, expand_);
    const auto& body = shape.body;
    const float s = std::max(0.f, value_);
    const float alpha = std::clamp(s * 2.2f, 0.f, 1.f), content = std::clamp((s - .55f) / .45f, 0.f, 1.f);
    canvas_.Rounded(body, shape.radius, 0x000000, alpha);
    SYSTEMTIME now{}; GetLocalTime(&now);
    shownMinute_ = now.wMinute; shownSecond_ = now.wSecond;
    if (content > .01f && canvas_.PushClip(body)) {
        static constexpr const wchar_t* englishMonths[]{L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
        const unsigned month = std::clamp<unsigned>(now.wMonth, 1, 12);
        wchar_t time[9]{};
        if (seconds_) swprintf_s(time, L"%02u:%02u:%02u", now.wHour, now.wMinute, now.wSecond);
        else swprintf_s(time, L"%02u:%02u", now.wHour, now.wMinute);
        const calendar::Date today{now.wYear, now.wMonth, now.wDay};
        const std::wstring date = english_ ? std::wstring(englishMonths[month - 1]) + L" " + std::to_wstring(now.wDay) :
            std::to_wstring(now.wMonth) + L"月" + std::to_wstring(now.wDay) + L"日";
        const std::wstring day = IslandCalendar::Weekday(today, english_);
        // The time row keeps its open layout and slides with the left edge.
        const float right = body.x + body.width, top = body.y;
        const float slide = (1 - content) * 10;
        canvas_.Text(time, {shape.rowLeft + 22 + slide, top, seconds_ ? 150.f : 110.f, CapsuleHeight}, 30, 0xffffff, content,
                     WidgetTextWeight::Bold);
        canvas_.Text(date, {right - 132 + slide, top + 13, 110, 20}, 14, 0xffffff, .92f * content,
                     WidgetTextWeight::Semibold, WidgetTextAlign::Right);
        canvas_.Text(day, {right - 132 + slide, top + 33, 110, 18}, 12, 0xffffff, .6f * content,
                     WidgetTextWeight::Medium, WidgetTextAlign::Right);
        const float calendarAlpha = std::clamp((shape.expand - .45f) / .55f, 0.f, 1.f) * content;
        if (calendarAlpha > .01f) {
            const WidgetRect card{body.x + CardPad, top + CapsuleHeight, IslandCalendar::DefaultWidth, IslandCalendar::ModuleHeight};
            calendar_.Draw({canvas_, today, english_, weather_, IslandCalendarStyle::Default,
                            expandTarget_ > 0 ? hover_ : -1, 0.f, hits_}, card, calendarAlpha);
            if (expandTarget_ <= 0) hits_.clear();
        }
        canvas_.PopClip();
    }
    if (target_ > 0) {
        if (expandTarget_ > 0) hits_.insert(hits_.begin(), {{body.x, body.y, body.width, CapsuleHeight}, FoldHit});
        else hits_.push_back({body, ExpandHit});
    }
    if (!canvas_.Finish(bitmap_)) return;
    surface_.Present(capsule_, bitmap_, &origin_);
}
int CornerClockWindow::HitAt(LPARAM client) const {
    const float x = GET_X_LPARAM(client) * 96.f / dpi_, y = GET_Y_LPARAM(client) * 96.f / dpi_;
    for (const auto& hit : hits_) if (Contains(hit.rect, x, y)) return hit.action;
    return -1;
}
void CornerClockWindow::Hover(int hit) {
    if (hit == hover_) return;
    hover_ = hit;
    if (expandTarget_ > 0) Paint();
}
LRESULT CALLBACK CornerClockWindow::SensorProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<CornerClockWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<CornerClockWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (self && message == WM_MOUSEMOVE) {
        for (std::size_t i = 0; i < self->sensors_.size(); ++i)
            if (self->sensors_[i].window == window) { self->Touch(i); break; }
        return 0;
    }
    if (message == WM_NCDESTROY) SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    return DefWindowProcW(window, message, w, l);
}
LRESULT CALLBACK CornerClockWindow::CapsuleProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<CornerClockWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<CornerClockWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(window, message, w, l);
    return self->OnCapsule(window, message, w, l);
}
LRESULT CornerClockWindow::OnCapsule(HWND window, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_MOUSEMOVE:
        if (!tracking_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            tracking_ = TrackMouseEvent(&track) != FALSE;
        }
        leftAt_ = 0;
        Hover(HitAt(l));
        return 0;
    case WM_MOUSELEAVE:
        tracking_ = false;
        Hover(-1);
        return 0;
    case WM_LBUTTONDOWN:
        pressed_ = HitAt(l);
        return 0;
    case WM_LBUTTONUP: {
        const int hit = HitAt(l), pressed = pressed_;
        pressed_ = -1;
        if (hit < 0 || hit != pressed || target_ == 0) return 0;
        if (hit == ExpandHit) Expand(true);
        else if (hit == FoldHit) Expand(false);
        else if (IslandCalendar::Owns(hit)) calendar_.Click(hit);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (expandTarget_ > 0 && IslandCalendar::Owns(hover_))
            calendar_.Wheel(GET_WHEEL_DELTA_WPARAM(w), IslandCalendarStyle::Default);
        return 0;
    case WM_TIMER:
        if (w == DwellTimer) {
            KillTimer(window, DwellTimer);
            POINT cursor{};
            if (touched_ < sensors_.size() && GetCursorPos(&cursor) &&
                NearCorner(cursor, sensors_[touched_].monitor, CornerZonePx)) Open(touched_);
        } else if (w == FrameTimer) {
            Step();
        } else if (w == CalendarTimer) {
            if (!calendar_.Animating()) KillTimer(window, CalendarTimer);
            if (IsWindowVisible(window)) Paint();
        } else if (w == WatchTimer) {
            const auto now = GetTickCount64();
            const bool inside = PointerInside();
            if (inside) pinned_ = false;
            if (inside || pinned_) leftAt_ = 0;
            else if (!leftAt_) leftAt_ = now;
            else if (now - leftAt_ >= (expandTarget_ > 0 ? ExpandedLeaveMs : LeaveMs)) { Close(); return 0; }
            SYSTEMTIME time{}; GetLocalTime(&time);
            if (time.wMinute != shownMinute_ || (seconds_ && time.wSecond != shownSecond_)) Paint();
        }
        return 0;
    case WM_WINDOWPOSCHANGED:
        // Fullscreen protection hid the capsule: settle closed without animating.
        if ((reinterpret_cast<WINDOWPOS*>(l)->flags & SWP_HIDEWINDOW) && target_ > 0) {
            KillTimer(window, FrameTimer); KillTimer(window, WatchTimer); KillTimer(window, CalendarTimer);
            value_ = velocity_ = target_ = 0;
            expand_ = expandVelocity_ = expandTarget_ = 0;
            hover_ = pressed_ = -1;
        }
        break;
    case WM_DISPLAYCHANGE:
        BuildSensors();
        break;
    case WM_SETTINGCHANGE:
        if (w == SPI_SETWORKAREA) BuildSensors();
        break;
    case WM_NCDESTROY:
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        break;
    default: break;
    }
    return DefWindowProcW(window, message, w, l);
}
}  // namespace lume::platform::windows
