#include "apps/shell/taskbar_companion_session.h"
#include "platform/windows/local_settings_file_store.h"
#include "platform/windows/taskbar_companion/corner_clock_window.h"
#include "platform/windows/taskbar_companion/ime_indicator_window.h"
#include "vendor/nlohmann/json.hpp"

namespace lume::shell {
namespace companion = taskbar::companion;
using platform::windows::CornerClockWindow;
using platform::windows::ImeIndicatorWindow;
using platform::windows::LocalSettingsFileStore;

struct TaskbarCompanionSession::Impl {
    Impl(HINSTANCE instance, std::string value, settings::IFileStore* files)
        : path(std::move(value)), store(files ? *files : local),
          loaded(path.empty() ? companion::LoadedPreferences{} : store.Load(path)), preferences(loaded.value),
          clock(instance), indicator(instance, [this](int offset) { Moved(offset); }) {}
    std::string path, error;
    LocalSettingsFileStore local;
    companion::PreferencesStore store;
    companion::LoadedPreferences loaded;
    companion::Preferences preferences;
    CornerClockWindow clock;
    ImeIndicatorWindow indicator;
    bool restored = false, stopped = false, saved = false;
    unsigned saves = 0;

    void Sync() {
        if (stopped || !restored) return;
        clock.SetSeconds(preferences.cornerClockSeconds);
        if (preferences.cornerClock) { if (!clock.Running() && !clock.Start()) error = "start"; }
        else clock.Stop();
        if (preferences.imeIndicator) { if (!indicator.Handle() && !indicator.Start(preferences.imeOffset)) error = "start"; }
        else indicator.Stop();
    }
    bool Apply(companion::Preferences next) {
        error.clear(); saved = false;
        if (next == preferences) return true;
        // Without a path (isolated verification hosts) preferences live in memory.
        if (!path.empty() && !store.Save(path, next)) { error = "save"; return false; }
        preferences = next; ++saves; saved = true;
        Sync();
        return true;
    }
    void Moved(int offset) {
        auto next = preferences; next.imeOffset = offset;
        if (next != preferences && (path.empty() || store.Save(path, next))) { preferences = next; ++saves; }
    }
    std::wstring State() const {
        const auto status = saves ? companion::LoadState::Loaded : loaded.state;
        const auto text = nlohmann::json{
            {"version", 1}, {"type", "taskbar-companion-state"},
            {"cornerClock", preferences.cornerClock}, {"cornerClockSeconds", preferences.cornerClockSeconds},
            {"imeIndicator", preferences.imeIndicator},
            {"cornerClockRunning", clock.Running()}, {"imeIndicatorRunning", indicator.Handle() != nullptr},
            {"loadStatus", companion::LoadStateName(status)}, {"error", error}, {"saved", saved}
        }.dump();
        return std::wstring(text.begin(), text.end());
    }
};

TaskbarCompanionSession::TaskbarCompanionSession(HINSTANCE instance, std::string path, settings::IFileStore* files)
    : impl_(std::make_unique<Impl>(instance, std::move(path), files)) {}
TaskbarCompanionSession::~TaskbarCompanionSession() { Shutdown(); }
void TaskbarCompanionSession::Restore() {
    if (impl_->stopped) return;
    impl_->restored = true;
    impl_->Sync();
}
void TaskbarCompanionSession::Shutdown() {
    impl_->stopped = true;
    impl_->clock.Stop();
    impl_->indicator.Stop();
}
std::optional<std::wstring> TaskbarCompanionSession::HandlePage(ui::PageCommand command) {
    auto next = impl_->preferences;
    switch (command) {
    case ui::PageCommand::TaskbarCornerClockOn: next.cornerClock = true; break;
    case ui::PageCommand::TaskbarCornerClockOff: next.cornerClock = false; break;
    case ui::PageCommand::TaskbarCornerClockSecondsOn: next.cornerClockSeconds = true; break;
    case ui::PageCommand::TaskbarCornerClockSecondsOff: next.cornerClockSeconds = false; break;
    case ui::PageCommand::TaskbarImeIndicatorOn: next.imeIndicator = true; break;
    case ui::PageCommand::TaskbarImeIndicatorOff: next.imeIndicator = false; break;
    default: return std::nullopt;
    }
    impl_->Apply(next);
    return impl_->State();
}
std::wstring TaskbarCompanionSession::State() const { return impl_->State(); }
void TaskbarCompanionSession::SetEnglish(bool english) { impl_->clock.SetEnglish(english); }
taskbar::companion::Preferences TaskbarCompanionSession::Preferences() const { return impl_->preferences; }
bool TaskbarCompanionSession::Running() const { return impl_->clock.Running() || impl_->indicator.Handle(); }
HWND TaskbarCompanionSession::ImeIndicatorHandle() const { return impl_->indicator.Handle(); }
bool TaskbarCompanionSession::CornerClockRunning() const { return impl_->clock.Running(); }
void TaskbarCompanionSession::SummonCornerClock(bool open) { impl_->clock.Summon(open); }
void TaskbarCompanionSession::ExpandCornerClock(bool open) { impl_->clock.Expand(open); }
bool TaskbarCompanionSession::CornerClockExpanded() const { return impl_->clock.Expanded(); }
}  // namespace lume::shell
