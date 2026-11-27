#pragma once
#include <windows.h>
#include <array>

namespace lume::platform::windows {
// Dock-only policy: no application window may be below the Dock. Other desktop
// widgets retain their existing direct-selection behavior. With "always on
// top" (SetPinned) the Dock instead stays in the topmost band above
// applications; fullscreen protection still hides it.
class DockDesktopLayer final {
public:
    static constexpr UINT Message = WM_APP + 0x7c2;
    static constexpr UINT_PTR FallbackTimer = 0x7c2;
    DockDesktopLayer() = default;
    DockDesktopLayer(const DockDesktopLayer&) = delete;
    DockDesktopLayer& operator=(const DockDesktopLayer&) = delete;
    ~DockDesktopLayer() { Stop(); }
    void Start(HWND icons, HWND bar);
    void Stop();
    void Place();
    bool Summon();
    void Restore();
    void Consumed() { pending_ = false; }
    // Survives Stop()/Start(): it is a user preference, not runtime state.
    // Does not restack; call Place() afterwards.
    void SetPinned(bool pinned);
    bool Pinned() const { return pinned_; }
    // Hidden by the user's shortcut while pinned; cleared by unpinning.
    // Does not restack; call Place() afterwards.
    void SetHidden(bool hidden) { hidden_ = pinned_ && hidden; }
    bool Hidden() const { return hidden_; }
    // True during shared foreground fullscreen/exclusive protection, or while
    // the user hid an always-on-top Dock.
    // Ordinary maximized/background windows just cover the resident Dock.
    bool Summoned() const { return summoned_; }
    bool Covered() const { return covered_; }
private:
    void Request();
    static void CALLBACK Event(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    HWND icons_ = nullptr, bar_ = nullptr;
    std::array<HWINEVENTHOOK, 4> hooks_{};
    void PlacePinned();
    void UpdateCovered();
    bool pending_ = false, covered_ = false, fallback_ = false, summoned_ = false, pinned_ = false;
    bool hidden_ = false, protected_ = false;  // user-hidden; fullscreen-protected
};
}  // namespace lume::platform::windows
