#pragma once
#include "core/dock/dock_model.h"
#include <windows.h>
#include <memory>
#include <functional>
#include <string>
#include <vector>

namespace lume::platform::windows {
namespace control_center { class PanelWorker; }
// Lume's own control center, opened from the Dock's right end so the quick
// settings (Wi-Fi, Bluetooth, hotspot, airplane mode, Project, energy saver,
// night light; the user picks and orders them in edit mode), volume, output,
// brightness and the notification icons stay reachable while the taskbar is
// hidden. Native Direct2D/DirectWrite UI; system calls run on a worker thread.
class ControlCenterWindow final {
  public:
    // The panel follows the Dock's material: Lume liquid or frosted glass,
    // or an opaque dark panel for "none".
    enum class Material { Liquid, Frosted, None };
    ControlCenterWindow();
    explicit ControlCenterWindow(std::shared_ptr<control_center::PanelWorker> worker, std::function<bool(HWND,const wchar_t*)> openSettings = {});
    ~ControlCenterWindow();
    ControlCenterWindow(const ControlCenterWindow &) = delete;
    ControlCenterWindow &operator=(const ControlCenterWindow &) = delete;
    // anchor: the control center icon on screen. Opens above it, or closes
    // when already open. A click that just closed the panel does not reopen it.
    bool Toggle(HINSTANCE instance, HWND owner, RECT anchor, Material material = Material::Liquid,
                dock::Edge edge = dock::Edge::Bottom);
    // Read one system snapshot asynchronously into a hidden lightweight HWND.
    // No browser/canvas/material is created and no hidden polling is retained.
    bool Prewarm(HINSTANCE instance, HWND owner, Material material = Material::Liquid);
    void Close();
    bool IsOpen() const noexcept;
    HWND Handle() const noexcept;
    // Quick-setting tiles to show, in order (ids from dock::ControlCenterTileCatalog).
    // An invalid layout is ignored. A layout being edited in the panel is kept.
    void SetTiles(std::vector<std::string> tiles);
    // Called once when the user finishes editing the tiles in the panel (Done,
    // Escape or closing the panel) and the layout changed. Not called while
    // this window is being destroyed.
    void OnTilesChanged(std::function<void(const std::vector<std::string>&)> changed);
    static void SetEnglish(bool english);
  private:
    bool Create(HINSTANCE instance, HWND owner, RECT anchor, Material material, bool show, dock::Edge edge = dock::Edge::Bottom);
    struct Impl;
    std::shared_ptr<Impl> impl_;
    std::vector<std::string> tiles_ = dock::DefaultControlCenterTiles();
    std::function<void(const std::vector<std::string>&)> tilesChanged_;
    std::shared_ptr<control_center::PanelWorker> worker_;
    std::function<bool(HWND,const wchar_t*)> openSettings_;
};
}  // namespace lume::platform::windows
