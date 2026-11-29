#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lume::platform::windows {
// The Start menu's pinned list and the apps and settings the launchpad search
// reaches beyond its own items. Both are read on a worker thread: each call
// returns the last finished read at once and starts a new read when its source
// has changed. Paths are normalized UTF-8; Store apps and Settings tasks are
// shell-item shortcuts under %LOCALAPPDATA%\Lume, so they draw, open and pin
// like any file.
class LaunchpadCatalog {
public:
    // `changed` runs on the worker thread after a read that changed a list.
    explicit LaunchpadCatalog(std::function<void()> changed);
    ~LaunchpadCatalog();
    LaunchpadCatalog(const LaunchpadCatalog&) = delete;
    LaunchpadCatalog& operator=(const LaunchpadCatalog&) = delete;
    // Start's pinned apps in Start order, folders flattened (Windows exports no
    // folder structure). Re-read when Start's layout file changes.
    std::vector<std::string> Pinned();
    // Start menu programs, Store apps and Control Panel tasks. Re-read at most
    // every few minutes.
    std::vector<std::string> Searchable();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace lume::platform::windows
