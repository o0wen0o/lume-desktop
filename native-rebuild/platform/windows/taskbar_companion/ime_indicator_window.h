#pragma once
#include "platform/windows/material/widget_material_runtime.h"
#include "platform/windows/taskbar_companion/ime_watcher.h"
#include "platform/windows/widget_ui/layered_surface.h"
#include "platform/windows/widget_ui/widget_canvas.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <string>

namespace lume::platform::windows {
// A small frosted square attached to the right edge of the primary display's
// work area. It shows the foreground input mode (中/英, あ/A, ENG...) without
// ever taking focus, and can be dragged along the edge.
// Fullscreen applications hide it through the shared window-layer policy.
class ImeIndicatorWindow final {
public:
    // Receives the new vertical offset (0..1000) after a drag.
    using Moved = std::function<void(int)>;
    ImeIndicatorWindow(HINSTANCE, Moved);
    ~ImeIndicatorWindow();
    ImeIndicatorWindow(const ImeIndicatorWindow&) = delete;
    ImeIndicatorWindow& operator=(const ImeIndicatorWindow&) = delete;
    bool Start(int offset);
    void Stop();
    void SetOffset(int offset);
    HWND Handle() const { return window_; }
    std::wstring Label() const { return label_; }
private:
    static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(HWND, UINT, WPARAM, LPARAM);
    RECT Work() const;
    int Side() const;
    POINT Origin(int offset) const;
    int OffsetFor(int top) const;
    void Place();
    void Paint();
    void UpdateMaterial();
    void SyncActivity();
    HINSTANCE instance_;
    Moved moved_;
    HWND window_ = nullptr;
    UINT dpi_ = 96;
    int offset_ = 500;
    POINT origin_{};
    bool pressed_ = false, dragging_ = false, hover_ = false;
    int pressY_ = 0, pressTop_ = 0;
    std::wstring label_;
    ImeWatcher watcher_;
    WidgetCanvas canvas_;
    WidgetBitmap bitmap_;
    LayeredSurface surface_;
    WidgetMaterialRuntime material_;
};
}  // namespace lume::platform::windows
