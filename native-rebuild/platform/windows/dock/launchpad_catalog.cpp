#include "platform/windows/dock/launchpad_catalog.h"
#include "core/organizer/organizer_model.h"
#include "platform/windows/dock/dock_sources.h"
#include "platform/windows/organizer/organizer_drop_target.h"
#include "platform/windows/organizer/organizer_text.h"
#include "vendor/nlohmann/json.hpp"
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>

namespace lume::platform::windows {
namespace {
constexpr ULONGLONG SearchableLifetimeMs = 5 * 60 * 1000;
constexpr DWORD ExportTimeoutMs = 20000;
constexpr const wchar_t* AppsFolder = L"shell:AppsFolder";
// "All Tasks": every Control Panel task, named in the system's language.
constexpr const wchar_t* TasksFolder = L"shell:::{ED7BA470-8E54-465E-825C-99712043E01C}";
constexpr const wchar_t* AppShortcuts = L"launchpad-apps";
constexpr const wchar_t* TaskShortcuts = L"launchpad-settings";

std::wstring LocalAppData() {
    PWSTR raw = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw)) && raw) result = raw;
    CoTaskMemFree(raw);
    return result;
}

// Start rewrites this file whenever its pinned layout changes; 0 when absent.
std::uint64_t LayoutStamp() {
    const auto local = LocalAppData();
    if (local.empty()) return 0;
    const auto file = local + L"\\Packages\\Microsoft.Windows.StartMenuExperienceHost_cw5n1h2txyewy\\LocalState\\start2.bin";
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data)) return 0;
    return (static_cast<std::uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
}

// Export-StartLayout is the only supported reader of Start's pinned list.
std::optional<std::string> ExportLayout(const std::atomic<bool>& stopping) {
    wchar_t temp[MAX_PATH + 1]{}, system[MAX_PATH]{};
    if (!GetTempPathW(ARRAYSIZE(temp), temp) || !GetSystemDirectoryW(system, ARRAYSIZE(system))) return std::nullopt;
    const std::wstring file = std::wstring(temp) + L"lume-start-layout-" + std::to_wstring(GetCurrentProcessId()) + L".json";
    const std::wstring powershell = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
    std::wstring quoted;
    for (const auto ch : file) quoted += ch == L'\'' ? std::wstring(L"''") : std::wstring(1, ch);
    std::wstring command = L"\"" + powershell + L"\" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"Export-StartLayout -Path '" +
                           quoted + L"'\"";
    DeleteFileW(file.c_str());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(powershell.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &startup, &process)) return std::nullopt;
    CloseHandle(process.hThread);
    bool finished = false;
    for (DWORD waited = 0; !stopping && waited < ExportTimeoutMs; waited += 100)
        if (WaitForSingleObject(process.hProcess, 100) == WAIT_OBJECT_0) { finished = true; break; }
    if (!finished) TerminateProcess(process.hProcess, 1);
    DWORD code = 1;
    if (finished) GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    std::optional<std::string> text;
    if (finished && code == 0) {
        std::ifstream input(file, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        if (content.rfind("\xef\xbb\xbf", 0) == 0) content.erase(0, 3);
        if (input.good() || input.eof()) text = std::move(content);
    }
    DeleteFileW(file.c_str());
    return text;
}

std::optional<std::string> AppShortcut(const std::wstring& appId) {
    return ShellLocationShortcut(std::wstring(AppsFolder) + L"\\" + appId, AppShortcuts, false);
}

std::vector<std::string> ParsePinned(const std::string& text) {
    std::vector<std::string> paths;
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object() || !json.contains("pinnedList") || !json.at("pinnedList").is_array()) return paths;
    std::set<std::string> seen;
    const auto push = [&](std::optional<std::string> path) {
        if (path && seen.insert(dock_sources::PathKey(*path)).second) paths.push_back(std::move(*path));
    };
    for (const auto& item : json.at("pinnedList")) {
        if (!item.is_object()) continue;
        if (item.contains("desktopAppLink") && item.at("desktopAppLink").is_string()) {
            const auto link = OrganizerWide(item.at("desktopAppLink").get<std::string>());
            std::wstring expanded(32768, L'\0');
            const DWORD length = ExpandEnvironmentStringsW(link.c_str(), expanded.data(), static_cast<DWORD>(expanded.size()));
            if (!length || length > expanded.size()) continue;
            expanded.resize(length - 1);
            if (GetFileAttributesW(expanded.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
            push(lume::organizer::NormalizeLocalPath(OrganizerUtf8(expanded)));
        } else {
            for (const auto* key : {"packagedAppId", "desktopAppId"})
                if (item.contains(key) && item.at(key).is_string()) { push(AppShortcut(OrganizerWide(item.at(key).get<std::string>()))); break; }
        }
    }
    return paths;
}

template<class Visit>
void EnumerateFolder(const wchar_t* folder, SIGDN form, const std::atomic<bool>& stopping, Visit visit) {
    IShellItem* root = nullptr;
    if (FAILED(SHCreateItemFromParsingName(folder, nullptr, IID_PPV_ARGS(&root))) || !root) return;
    IEnumShellItems* items = nullptr;
    if (SUCCEEDED(root->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items))) && items) {
        IShellItem* child = nullptr;
        while (!stopping && items->Next(1, &child, nullptr) == S_OK && child) {
            PWSTR name = nullptr;
            if (SUCCEEDED(child->GetDisplayName(form, &name)) && name) { visit(child, std::wstring(name)); CoTaskMemFree(name); }
            child->Release();
            child = nullptr;
        }
        items->Release();
    }
    root->Release();
}

std::vector<std::string> ReadSearchable(const std::atomic<bool>& stopping) {
    auto paths = dock_sources::StartMenuPaths();
    // Packaged apps are "<family>!<app>"; desktop programs listed here are
    // already among the Start menu shortcuts.
    EnumerateFolder(AppsFolder, SIGDN_PARENTRELATIVEPARSING, stopping, [&](IShellItem*, const std::wstring& id) {
        if (id.find(L'!') != std::wstring::npos && id.find(L'\\') == std::wstring::npos)
            if (auto path = AppShortcut(id)) paths.push_back(std::move(*path));
    });
    // Task parsing names do not parse back, so the shortcut keeps the item itself.
    EnumerateFolder(TasksFolder, SIGDN_NORMALDISPLAY, stopping, [&](IShellItem* task, const std::wstring&) {
        if (auto path = ShellItemShortcut(task, TaskShortcuts, false)) paths.push_back(std::move(*path));
    });
    std::set<std::string> seen;
    std::vector<std::string> unique;
    for (auto& path : paths)
        if (seen.insert(dock_sources::PathKey(path)).second) unique.push_back(std::move(path));
    return unique;
}
}  // namespace

struct LaunchpadCatalog::Impl {
    std::function<void()> changed;
    std::mutex lock;
    std::condition_variable wake;
    bool wantPinned = false, wantSearchable = false, stopping = false;
    std::atomic<bool> stop{false};
    std::optional<std::uint64_t> pinnedStamp;
    ULONGLONG searchableAt = 0;
    std::vector<std::string> pinned, searchable;
    std::thread worker;

    void Run() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        for (;;) {
            bool readPinned = false, readSearchable = false;
            {
                std::unique_lock guard(lock);
                wake.wait(guard, [this] { return stopping || wantPinned || wantSearchable; });
                if (stopping) break;
                std::swap(readPinned, wantPinned);
                std::swap(readSearchable, wantSearchable);
            }
            bool different = false;
            if (readPinned) {
                // A failed export keeps the previous list until the layout changes again.
                if (const auto text = ExportLayout(stop)) {
                    auto next = ParsePinned(*text);
                    const std::scoped_lock guard(lock);
                    if (next != pinned) { pinned = std::move(next); different = true; }
                }
            }
            if (readSearchable && !stop) {
                auto next = ReadSearchable(stop);
                const std::scoped_lock guard(lock);
                if (!stop && next != searchable) { searchable = std::move(next); different = true; }
            }
            if (different && !stop && changed) changed();
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

LaunchpadCatalog::LaunchpadCatalog(std::function<void()> changed) : impl_(std::make_unique<Impl>()) {
    impl_->changed = std::move(changed);
    impl_->worker = std::thread([impl = impl_.get()] { impl->Run(); });
}

LaunchpadCatalog::~LaunchpadCatalog() {
    {
        const std::scoped_lock guard(impl_->lock);
        impl_->stopping = true;
    }
    impl_->stop = true;
    impl_->wake.notify_all();
    if (impl_->worker.joinable()) impl_->worker.join();
}

std::vector<std::string> LaunchpadCatalog::Pinned() {
    const auto stamp = LayoutStamp();
    const std::scoped_lock guard(impl_->lock);
    if (impl_->pinnedStamp != stamp) {
        impl_->pinnedStamp = stamp;
        impl_->wantPinned = true;
        impl_->wake.notify_one();
    }
    return impl_->pinned;
}

std::vector<std::string> LaunchpadCatalog::Searchable() {
    const auto now = GetTickCount64();
    const std::scoped_lock guard(impl_->lock);
    if (!impl_->searchableAt || now - impl_->searchableAt >= SearchableLifetimeMs) {
        impl_->searchableAt = now ? now : 1;
        impl_->wantSearchable = true;
        impl_->wake.notify_one();
    }
    return impl_->searchable;
}
}  // namespace lume::platform::windows
