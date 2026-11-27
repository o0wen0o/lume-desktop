#pragma once
#include "core/music/music_provider_account.h"
#include <filesystem>
#include <functional>

namespace lume::platform::windows {
bool FoliaRuntimeAvailable(const std::filesystem::path& executableDirectory,
    const std::filesystem::path& accountsRoot) noexcept;
// Blocking worker operation. Public errors are cancelled, network, timeout,
// invalid-response, storage or unavailable. Never opens a window or retries.
std::filesystem::path EnsureFoliaRuntime(const std::filesystem::path& executableDirectory,
    const std::filesystem::path& accountsRoot, const music::auth::Cancelled& cancelled,
    const std::function<void(std::string_view)>& phase = {});
}
