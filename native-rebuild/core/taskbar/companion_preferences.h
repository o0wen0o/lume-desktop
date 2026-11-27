#pragma once
#include "core/settings/file_store.h"
#include <cstddef>
#include <string>
#include <string_view>

// Taskbar companions stand in for what a fully hidden taskbar no longer shows:
// a clock capsule summoned from the bottom-right screen corner, and an input
// method indicator attached to the right screen edge. They are stored apart
// from the taskbar recovery journal and never touch the system taskbar.
namespace lume::taskbar::companion {
constexpr int MaxImeOffset = 1000;
struct Preferences {
    bool cornerClock = false;
    bool cornerClockSeconds = false;  // The capsule's time includes seconds.
    bool imeIndicator = false;
    // Vertical position of the indicator along the right edge, in thousandths
    // of the free work-area height (0 top, 1000 bottom).
    int imeOffset = 500;
};
inline bool operator==(const Preferences& a, const Preferences& b) {
    return a.cornerClock == b.cornerClock && a.cornerClockSeconds == b.cornerClockSeconds &&
           a.imeIndicator == b.imeIndicator && a.imeOffset == b.imeOffset;
}
inline bool operator!=(const Preferences& a, const Preferences& b) { return !(a == b); }
inline bool Valid(const Preferences& p) { return p.imeOffset >= 0 && p.imeOffset <= MaxImeOffset; }

constexpr std::size_t MaxPreferencesBytes = 1024;
bool Encode(const Preferences&, std::string&);
bool Decode(std::string_view, Preferences&);
enum class LoadState { Fresh, Loaded, Recovered, Failed };
struct LoadedPreferences { Preferences value; LoadState state = LoadState::Fresh; };
class PreferencesStore final {
public:
    explicit PreferencesStore(settings::IFileStore& files) : files_(files) {}
    LoadedPreferences Load(const std::string&) const;
    bool Save(const std::string&, const Preferences&);
private:
    settings::IFileStore& files_;
};
const char* LoadStateName(LoadState);
}  // namespace lume::taskbar::companion
