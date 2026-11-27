#include "platform/windows/taskbar_companion/ime_indicator_window.h"
#include "platform/windows/widget_ui/window_layer_policy.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace lume::platform::windows {
namespace {
constexpr wchar_t ClassName[] = L"LumeImeIndicator";
constexpr UINT ReadingChanged = WM_APP + 0x2c1;
constexpr float SideDip = 34, MarginDip = 4, RadiusDip = 10;
constexpr int DragThresholdPx = 4;
}

ImeIndicatorWindow::ImeIndicatorWindow(HINSTANCE instance, Moved moved) : instance_(instance), moved_(std::move(moved)) {}
ImeIndicatorWindow::~ImeIndicatorWindow() { Stop(); }

bool ImeIndicatorWindow::Start(int offset) {
    offset_ = std::clamp(offset, 0, 1000);
    if (window_) { Place(); return true; }
    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.hInstance = instance_; wc.lpfnWndProc = WindowProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_SIZENS); wc.lpszClassName = ClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, ClassName,
                              L"Lume Input Indicator", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance_, this);
    if (!window_) return false;
    if (!window_layer::Register(window_, window_layer::Kind::Island, nullptr, true, true)) { Stop(); return false; }
    dpi_ = GetDpiForWindow(window_);
    if (!dpi_) dpi_ = 96;
    if (!watcher_.Start(window_, ReadingChanged)) { Stop(); return false; }
    label_ = taskbar::companion::ImeLabel(watcher_.Reading());
    Place();
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateMaterial();
    SyncActivity();
    return true;
}
void ImeIndicatorWindow::Stop() {
    watcher_.Stop();
    material_.Detach();
    if (window_) {
        const HWND closing = window_;
        if (GetCapture() == closing) ReleaseCapture();
        window_ = nullptr;
        DestroyWindow(closing);
    }
    surface_.Release();
    pressed_ = dragging_ = hover_ = false;
}
void ImeIndicatorWindow::SetOffset(int offset) {
    offset = std::clamp(offset, 0, 1000);
    if (offset == offset_) return;
    offset_ = offset;
    if (window_ && !dragging_) Place();
}
RECT ImeIndicatorWindow::Work() const {
    MONITORINFO info{}; info.cbSize = sizeof(info);
    const POINT origin{0, 0};
    GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &info);
    return info.rcWork;
}
int ImeIndicatorWindow::Side() const { return std::max(1, static_cast<int>(std::lround(SideDip * dpi_ / 96.f))); }
POINT ImeIndicatorWindow::Origin(int offset) const {
    const auto work = Work();
    const int side = Side(), margin = static_cast<int>(std::lround(MarginDip * dpi_ / 96.f));
    const int range = std::max(0, static_cast<int>(work.bottom - work.top) - side);
    return {work.right - side - margin, work.top + static_cast<int>(std::lround(range * offset / 1000.0))};
}
int ImeIndicatorWindow::OffsetFor(int top) const {
    const auto work = Work();
    const int range = std::max(1, static_cast<int>(work.bottom - work.top) - Side());
    return std::clamp(static_cast<int>(std::lround((top - work.top) * 1000.0 / range)), 0, 1000);
}
void ImeIndicatorWindow::Place() {
    if (!window_) return;
    origin_ = Origin(offset_);
    Paint();
}
void ImeIndicatorWindow::Paint() {
    if (!window_) return;
    const float side = SideDip;
    if (!canvas_.Begin(side, side, dpi_)) return;
    const bool glass = material_.State() == WidgetMaterialState::Ready;
    // Glass carries the blur; a light dark tint keeps white text legible on
    // bright wallpapers. Without glass, a translucent dark panel stands in.
    canvas_.Rounded({0, 0, side, side}, RadiusDip, glass ? 0x000000 : 0x1c1c1e, glass ? .18f : .78f);
    if (hover_ || pressed_) canvas_.Rounded({0, 0, side, side}, RadiusDip, 0xffffff, pressed_ ? .16f : .09f);
    const float size = label_.size() <= 1 ? 16.f : label_.size() == 2 ? 13.f : 11.f;
    canvas_.Text(label_, {0, 0, side, side}, size, 0xffffff, 1.f, WidgetTextWeight::Semibold, WidgetTextAlign::Center);
    if (!canvas_.Finish(bitmap_)) return;
    surface_.Present(window_, bitmap_, &origin_);
}
void ImeIndicatorWindow::UpdateMaterial() {
    if (!window_ || !IsWindowVisible(window_)) { material_.Detach(); return; }
    LumeMaterialParameters p{};
    p.size = sizeof(p); p.owner = window_;
    p.frosted = 1; p.opticalProfile = 1; p.lightForeground = 1;
    BOOL animation = TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animation, 0);
    p.reducedMotion = !animation;
    p.contactX = -.62f; p.contactY = -.85f;
    p.cornerRadius = RadiusDip;
    if (material_.State() == WidgetMaterialState::Detached) material_.Attach(p);
    else material_.Update(p);
}
// While fullscreen protection hides the square, the watcher queries nothing,
// so a game never receives cross-process IME requests from Lume.
void ImeIndicatorWindow::SyncActivity() {
    const bool visible = window_ && IsWindowVisible(window_);
    watcher_.SetActive(visible);
    if (!visible) material_.Detach();
    else if (material_.State() == WidgetMaterialState::Detached) UpdateMaterial();
}
LRESULT CALLBACK ImeIndicatorWindow::WindowProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<ImeIndicatorWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<ImeIndicatorWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self || (self->window_ && self->window_ != window)) return DefWindowProcW(window, message, w, l);
    return self->Handle(window, message, w, l);
}
LRESULT ImeIndicatorWindow::Handle(HWND window, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case ReadingChanged: {
        const auto next = taskbar::companion::ImeLabel(watcher_.Reading());
        if (next != label_) { label_ = next; Paint(); }
        return 0;
    }
    case WM_LBUTTONDOWN:
        pressed_ = true; dragging_ = false;
        { POINT cursor{}; GetCursorPos(&cursor); pressY_ = cursor.y; pressTop_ = origin_.y; }
        SetCapture(window);
        Paint();
        return 0;
    case WM_MOUSEMOVE: {
        if (!hover_) {
            hover_ = true;
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            Paint();
        }
        if (!pressed_) return 0;
        POINT cursor{}; GetCursorPos(&cursor);
        if (!dragging_ && std::abs(cursor.y - pressY_) < DragThresholdPx) return 0;
        if (!dragging_) { dragging_ = true; SetCursor(LoadCursorW(nullptr, IDC_SIZENS)); }
        const auto work = Work();
        origin_.y = std::clamp(static_cast<int>(pressTop_ + cursor.y - pressY_), static_cast<int>(work.top),
                               std::max(static_cast<int>(work.top), static_cast<int>(work.bottom) - Side()));
        origin_.x = Origin(0).x;
        Paint();
        return 0;
    }
    case WM_SETCURSOR:
        if (dragging_) { SetCursor(LoadCursorW(nullptr, IDC_SIZENS)); return TRUE; }
        break;
    case WM_MOUSELEAVE:
        hover_ = false;
        if (!pressed_) Paint();
        return 0;
    case WM_LBUTTONUP: {
        const bool wasPressed = pressed_, dragged = dragging_;
        pressed_ = dragging_ = false;
        if (GetCapture() == window) ReleaseCapture();
        if (!wasPressed) return 0;
        if (dragged) {
            offset_ = OffsetFor(origin_.y);
            origin_ = Origin(offset_);
            if (moved_) moved_(offset_);
        }
        Paint();
        return 0;
    }
    case WM_CANCELMODE: case WM_CAPTURECHANGED:
        if (pressed_ && (message == WM_CANCELMODE || reinterpret_cast<HWND>(l) != window)) {
            pressed_ = false;
            if (dragging_) { dragging_ = false; origin_ = Origin(offset_); }
            Paint();
        }
        break;
    case WM_RBUTTONUP: return 0;
    case WM_DPICHANGED:
        dpi_ = HIWORD(w);
        Place(); UpdateMaterial();
        return 0;
    case WM_DISPLAYCHANGE:
        dpi_ = GetDpiForWindow(window);
        if (!dpi_) dpi_ = 96;
        Place();
        return 0;
    case WM_SETTINGCHANGE:
        if (w == SPI_SETWORKAREA) Place();
        break;
    case WM_WINDOWPOSCHANGED:
        if (reinterpret_cast<WINDOWPOS*>(l)->flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW)) SyncActivity();
        break;
    case LumeMaterialStatusChangedMessage:
        Paint();
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        break;
    default: break;
    }
    return DefWindowProcW(window, message, w, l);
}
}  // namespace lume::platform::windows
