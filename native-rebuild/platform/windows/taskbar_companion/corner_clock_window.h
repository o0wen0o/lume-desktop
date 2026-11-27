#pragma once
#include "core/dynamic_island/island_model.h"
#include "platform/windows/dynamic_island/island_calendar.h"
#include "platform/windows/widget_ui/layered_surface.h"
#include "platform/windows/widget_ui/widget_canvas.h"
#include <windows.h>
#include <vector>

namespace lume::platform::windows {
// A clock capsule in the style of the Dynamic Island, summoned by resting the
// pointer in the bottom-right corner of a display. Each display whose
// bottom-right corner is an outer corner of the desktop gets a 2x2 px sensor
// window; nothing polls the cursor until a sensor is touched. The capsule
// springs out of the corner and retracts once the pointer leaves it. Clicking
// it opens the island's calendar module below the time; clicking the time
// row folds the calendar away again.
class CornerClockWindow final {
public:
    explicit CornerClockWindow(HINSTANCE);
    ~CornerClockWindow();
    CornerClockWindow(const CornerClockWindow&) = delete;
    CornerClockWindow& operator=(const CornerClockWindow&) = delete;
    bool Start();
    void Stop();
    void SetEnglish(bool english);
    void SetSeconds(bool seconds);
    bool Running() const { return capsule_ != nullptr; }
    bool Shown() const { return capsule_ && target_ > 0; }
    bool Expanded() const { return capsule_ && expandTarget_ > 0; }
    std::size_t Sensors() const { return sensors_.size(); }
    // Opens or closes the capsule on the primary display (tests and previews);
    // it stays open until the pointer has entered and left it.
    void Summon(bool open);
    // Opens or folds the calendar of an open capsule (tests).
    void Expand(bool open);
private:
    struct Sensor { HWND window = nullptr; RECT monitor{}, work{}; };
    struct Geometry { WidgetRect body; float radius, rowLeft, expand; };
    static LRESULT CALLBACK SensorProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK CapsuleProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT OnCapsule(HWND, UINT, WPARAM, LPARAM);
    void BuildSensors();
    void DestroySensors();
    void Touch(std::size_t sensor);
    void Open(std::size_t sensor);
    void Close();
    bool PointerInside() const;
    void Arm();
    void Step();
    void Paint();
    Geometry Layout(float open, float expand) const;
    int HitAt(LPARAM client) const;
    void Hover(int hit);
    HINSTANCE instance_;
    HWND capsule_ = nullptr;
    std::vector<Sensor> sensors_;
    std::size_t active_ = 0, touched_ = 0;
    bool english_ = false, seconds_ = false, tracking_ = false;
    // A summoned capsule stays open until the pointer has visited it.
    bool pinned_ = false;
    UINT dpi_ = 96;
    POINT origin_{};
    // Springs: open (0 closed .. 1 open) and expand (0 capsule .. 1 calendar),
    // both overshooting slightly like the island.
    float value_ = 0, velocity_ = 0, target_ = 0;
    float expand_ = 0, expandVelocity_ = 0, expandTarget_ = 0;
    ULONGLONG lastStep_ = 0, leftAt_ = 0;
    WORD shownSecond_ = 0xffff, shownMinute_ = 0xffff;
    int hover_ = -1, pressed_ = -1;
    IslandCalendar calendar_;
    dynamic_island::Weather weather_;
    std::vector<IslandCalendar::Hit> hits_;
    WidgetCanvas canvas_;
    WidgetBitmap bitmap_;
    LayeredSurface surface_;
};
}  // namespace lume::platform::windows
