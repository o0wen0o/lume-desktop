#include "platform/windows/dock/dock_badges.h"
#include "core/dock/dock_badge.h"
#include "platform/windows/dock/dock_sources.h"
#include "platform/windows/organizer/organizer_text.h"
#include <appmodel.h>
#include <shlobj.h>
#include <winsqlite/winsqlite3.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace lume::platform::windows {
namespace {
constexpr UINT BadgesRead = WM_APP + 0x7b8;
constexpr auto ReadInterval = std::chrono::seconds(1);
constexpr wchar_t WindowClass[] = L"LumeDockBadges";

std::wstring NotificationStore() {
    PWSTR raw = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw)) && raw)
        result = std::wstring(raw) + L"\\Microsoft\\Windows\\Notifications\\wpndatabase.db";
    CoTaskMemFree(raw);
    return result;
}
sqlite3_int64 FileTimeNow() {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    return static_cast<sqlite3_int64>((static_cast<unsigned long long>(now.dwHighDateTime) << 32) | now.dwLowDateTime);
}
std::string Column(sqlite3_stmt* row, int index) {
    const auto* data = static_cast<const char*>(sqlite3_column_blob(row, index));
    return data ? std::string(data, static_cast<std::size_t>(sqlite3_column_bytes(row, index))) : std::string{};
}
}  // namespace

std::optional<DockBadgeCounts> ReadDockBadges(const std::wstring& database) {
    if (database.empty()) return std::nullopt;
    // Opened and closed for each read, so Windows can always replace its file.
    sqlite3* store = nullptr;
    sqlite3_stmt* query = nullptr;
    std::optional<DockBadgeCounts> result;
    if (sqlite3_open_v2(OrganizerUtf8(database).c_str(), &store, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, nullptr) == SQLITE_OK &&
        sqlite3_prepare_v2(store,
            "SELECT h.PrimaryId, n.Payload FROM Notification n JOIN NotificationHandler h ON h.RecordId = n.HandlerId "
            "WHERE n.Type = 'badge' AND (COALESCE(n.ExpiryTime, 0) = 0 OR n.ExpiryTime > ?1)",
            -1, &query, nullptr) == SQLITE_OK &&
        sqlite3_bind_int64(query, 1, FileTimeNow()) == SQLITE_OK) {
        DockBadgeCounts counts;
        int step = SQLITE_ROW;
        while ((step = sqlite3_step(query)) == SQLITE_ROW) {
            // The id is an AppUserModelID, "Family!App".
            const auto id = Column(query, 0);
            const auto bang = id.find('!');
            if (bang == std::string::npos || !bang) continue;
            const int value = dock::BadgeValue(Column(query, 1));
            // A Dock icon cannot tell the apps of one package apart: a count
            // wins over a dot, and the larger count over the smaller.
            auto& shown = counts[dock_sources::PathKey(id.substr(0, bang))];
            if (value > shown || (value == dock::DotBadge && shown == dock::NoBadge)) shown = value;
        }
        if (step == SQLITE_DONE) result = std::move(counts);
    }
    sqlite3_finalize(query);
    sqlite3_close(store);
    return result;
}

std::string DockPackageFamily(const std::string& executable) {
    const auto path = OrganizerWide(executable);
    constexpr std::wstring_view folder = L"\\WindowsApps\\";
    for (std::size_t at = 0; at + folder.size() < path.size(); ++at) {
        if (_wcsnicmp(path.c_str() + at, folder.data(), folder.size()) != 0) continue;
        const auto begin = at + folder.size();
        const auto end = path.find(L'\\', begin);
        if (end == std::wstring::npos) return {};
        wchar_t family[PACKAGE_FAMILY_NAME_MAX_LENGTH + 1]{};
        UINT32 length = ARRAYSIZE(family);
        if (PackageFamilyNameFromFullName(path.substr(begin, end - begin).c_str(), &length, family) != ERROR_SUCCESS) return {};
        return dock_sources::PathKey(OrganizerUtf8(family));
    }
    return {};
}

struct DockBadges::Impl {
    std::function<void()> changed;
    std::wstring database;
    HWND window = nullptr;
    UINT shellMessage = 0;
    // Programs (path keys) that flashed and have not been activated since.
    std::map<std::string, HWND> flashing;
    std::thread worker;
    mutable std::mutex lock;
    std::condition_variable wake;
    DockBadgeCounts counts;  // guarded by lock, as are the two flags
    bool stopping = false, paused = false;

    void Run(HWND target) {
        std::unique_lock guard(lock);
        while (!stopping) {
            if (paused) {
                wake.wait(guard, [&] { return stopping || !paused; });
                continue;
            }
            guard.unlock();
            auto next = ReadDockBadges(database);
            guard.lock();
            if (stopping) break;
            // A failed read keeps the last badges.
            if (next && *next != counts) {
                counts = std::move(*next);
                PostMessageW(target, BadgesRead, 0, 0);
            }
            wake.wait_for(guard, ReadInterval, [&] { return stopping || paused; });
        }
    }
    void Shell(WPARAM event, HWND source) {
        if (event == HSHELL_FLASH) {
            const auto program = dock_sources::PathKey(dock_sources::WindowProgram(source));
            // The user is already looking at a program in front.
            if (program.empty() || program == dock_sources::PathKey(dock_sources::WindowProgram(GetForegroundWindow()))) return;
            // A program can flash many times for one message.
            if (flashing.insert_or_assign(program, source).second && changed) changed();
        } else if (event == HSHELL_WINDOWACTIVATED || event == HSHELL_RUDEAPPACTIVATED) {
            if (flashing.empty()) return;
            if (flashing.erase(dock_sources::PathKey(dock_sources::WindowProgram(source))) && changed) changed();
        } else if (event == HSHELL_WINDOWDESTROYED) {
            for (auto it = flashing.begin(); it != flashing.end(); ++it) {
                if (it->second != source) continue;
                flashing.erase(it);
                if (changed) changed();
                return;
            }
        }
    }
    static LRESULT CALLBACK Procedure(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (self && message == BadgesRead) {
            if (self->changed) self->changed();
            return 0;
        }
        if (self && self->shellMessage && message == self->shellMessage) {
            self->Shell(w, reinterpret_cast<HWND>(l));
            return 0;
        }
        return DefWindowProcW(hwnd, message, w, l);
    }
};

DockBadges::DockBadges(std::function<void()> changed, std::wstring database) : impl_(std::make_unique<Impl>()) {
    impl_->changed = std::move(changed);
    impl_->database = database.empty() ? NotificationStore() : std::move(database);
}
DockBadges::~DockBadges() { Stop(); }

bool DockBadges::Start(HINSTANCE instance) {
    auto& s = *impl_;
    if (s.window) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpfnWndProc = Impl::Procedure;
    wc.lpszClassName = WindowClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    s.shellMessage = RegisterWindowMessageW(L"SHELLHOOK");
    // Shell hook messages reach top-level windows, not message-only ones.
    s.window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WindowClass, L"", WS_POPUP, 0, 0, 0, 0,
                               nullptr, nullptr, instance, &s);
    if (!s.window) return false;
    // Without the hook, programs that publish a count still get their badge.
    RegisterShellHookWindow(s.window);
    s.stopping = false;
    s.worker = std::thread([&s, target = s.window] { s.Run(target); });
    return true;
}

void DockBadges::Stop() {
    auto& s = *impl_;
    {
        const std::scoped_lock guard(s.lock);
        s.stopping = true;
    }
    s.wake.notify_all();
    if (s.worker.joinable()) s.worker.join();
    if (s.window) {
        DeregisterShellHookWindow(s.window);
        DestroyWindow(std::exchange(s.window, nullptr));
    }
    s.counts.clear();
    s.flashing.clear();
}

void DockBadges::SetPaused(bool paused) {
    {
        const std::scoped_lock guard(impl_->lock);
        impl_->paused = paused;
    }
    impl_->wake.notify_all();
}

int DockBadges::For(const std::string& executable) const {
    if (executable.empty()) return dock::NoBadge;
    if (const auto family = DockPackageFamily(executable); !family.empty()) {
        const std::scoped_lock guard(impl_->lock);
        // A published badge is exact, including zero after messages are read
        // on another device, so it overrides an earlier flash.
        const auto found = impl_->counts.find(family);
        if (found != impl_->counts.end()) return found->second;
    }
    return !impl_->flashing.empty() && impl_->flashing.count(dock_sources::PathKey(executable)) ? dock::DotBadge : dock::NoBadge;
}
}  // namespace lume::platform::windows
