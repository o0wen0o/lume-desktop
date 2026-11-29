// Prints what the launchpad catalog reads on this machine: Start's pinned list
// and the search catalog. Needs a signed-in desktop session (Start, PowerShell).
#include "platform/windows/dock/launchpad_catalog.h"
#include <windows.h>
#include <objbase.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

int main() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::atomic<int> changes{0};
    std::vector<std::string> pinned, searchable;
    {
        lume::platform::windows::LaunchpadCatalog catalog([&] { ++changes; });
        catalog.Pinned();
        catalog.Searchable();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (std::chrono::steady_clock::now() < deadline) {
            pinned = catalog.Pinned();
            searchable = catalog.Searchable();
            if (!pinned.empty() && !searchable.empty()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }
    std::printf("pinned=%zu searchable=%zu changes=%d\n", pinned.size(), searchable.size(), changes.load());
    for (const auto& path : pinned) std::printf("  pin  %s\n", path.c_str());
    for (std::size_t i = 0; i < searchable.size() && i < 12; ++i) std::printf("  find %s\n", searchable[i].c_str());
    if (searchable.size() > 12) std::printf("  find ... and %zu more\n", searchable.size() - 12);
    CoUninitialize();
    return pinned.empty() || searchable.empty() ? 1 : 0;
}
