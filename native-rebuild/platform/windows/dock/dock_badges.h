#pragma once
#include <windows.h>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace lume::platform::windows {
// Badges by package family name (lower case), read from Windows' notification
// store. Only badge records are read, never the text of a notification.
// Nothing when the store is missing, busy or has an unknown layout.
using DockBadgeCounts = std::map<std::string, int>;
std::optional<DockBadgeCounts> ReadDockBadges(const std::wstring& database);
// The package family (lower case) of a program installed under WindowsApps;
// empty for any other program.
std::string DockPackageFamily(const std::string& executable);

// Unread badges for Dock icons, from two sources:
//   - packaged programs (Teams, WhatsApp) publish a count to Windows, which
//     keeps it in the notification store; there is no API to read another
//     program's badge, so the store is read on a worker thread;
//   - other programs only flash their taskbar button, which shows a dot until
//     one of their windows is activated.
// Used from one thread; `changed` runs on that thread through its message loop.
class DockBadges final {
public:
    // An empty database path means the current user's notification store.
    explicit DockBadges(std::function<void()> changed, std::wstring database = {});
    ~DockBadges();
    DockBadges(const DockBadges&) = delete;
    DockBadges& operator=(const DockBadges&) = delete;
    bool Start(HINSTANCE);
    void Stop();
    // Stops reading the store, for example while a game runs.
    void SetPaused(bool);
    // dock::NoBadge, dock::DotBadge or an unread count for a program's path.
    int For(const std::string& executable) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace lume::platform::windows
