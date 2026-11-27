#pragma once
#include "core/taskbar/companion_preferences.h"
#include "core/ui/page_bridge.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lume::shell {
// The corner clock capsule and the input method indicator shown on the
// Taskbar settings page. Independent of the taskbar runtime and its journal.
class TaskbarCompanionSession final {
public:
    TaskbarCompanionSession(HINSTANCE, std::string preferencesPath, settings::IFileStore* = nullptr);
    ~TaskbarCompanionSession();
    TaskbarCompanionSession(const TaskbarCompanionSession&) = delete;
    TaskbarCompanionSession& operator=(const TaskbarCompanionSession&) = delete;
    void Restore();
    void Shutdown();
    // The state message for a taskbarCompanion command; nullopt for any other.
    std::optional<std::wstring> HandlePage(ui::PageCommand);
    std::wstring State() const;
    void SetEnglish(bool);
    taskbar::companion::Preferences Preferences() const;
    bool Running() const;
    // Seams for tests: the live windows, or null while a feature is off.
    HWND ImeIndicatorHandle() const;
    bool CornerClockRunning() const;
    void SummonCornerClock(bool open);
    void ExpandCornerClock(bool open);
    bool CornerClockExpanded() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace lume::shell
