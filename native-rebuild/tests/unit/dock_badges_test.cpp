// Dock unread badges: badge XML, the notification store reader against a
// stand-in database, taskbar flashes, and drawing. The user's own notification
// store is never opened.
#include "core/dock/dock_badge.h"
#include "platform/windows/dock/dock_badge_view.h"
#include "platform/windows/dock/dock_badges.h"
#include "platform/windows/dock/dock_sources.h"
#include "platform/windows/dock/dock_window.h"
#include "platform/windows/organizer/organizer_text.h"
#include <objbase.h>
#include <winsqlite/winsqlite3.h>
#include <algorithm>
#include <functional>
#include <iostream>
#include <set>

using namespace lume::platform::windows;
using lume::dock::BadgeText;
using lume::dock::BadgeValue;
using lume::dock::DotBadge;
using lume::dock::NoBadge;
namespace {
int failures = 0;
void Check(bool ok, const char* text) { if (!ok) { std::cerr << "FAIL: " << text << '\n'; ++failures; } }
bool Eventually(const std::function<bool()>& done) {
    const auto end = GetTickCount64() + 5000;
    while (!done()) {
        if (GetTickCount64() > end) return false;
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(5);
    }
    return true;
}
struct Store {
    std::wstring path;
    sqlite3* db = nullptr;
    Store() {
        wchar_t temp[MAX_PATH + 1]{};
        GetTempPathW(ARRAYSIZE(temp), temp);
        path = std::wstring(temp) + L"lume-dock-badges-" + std::to_wstring(GetCurrentProcessId()) + L".db";
        Remove();
        Check(sqlite3_open(OrganizerUtf8(path).c_str(), &db) == SQLITE_OK, "create stand-in store");
        // The columns Lume reads, in the write-ahead mode Windows uses.
        Run("PRAGMA journal_mode=WAL;"
            "CREATE TABLE NotificationHandler(RecordId INTEGER PRIMARY KEY, PrimaryId TEXT NOT NULL COLLATE NOCASE);"
            "CREATE TABLE Notification([Order] INTEGER PRIMARY KEY, HandlerId INTEGER, Type TEXT NOT NULL, Payload BLOB, ExpiryTime INT64);"
            "INSERT INTO NotificationHandler VALUES(1,'MSTeams_8wekyb3d8bbwe!MSTeams'),(2,'Chat_8wekyb3d8bbwe!App'),(3,'Old_8wekyb3d8bbwe!App'),"
            "(4,'Two_8wekyb3d8bbwe!A'),(5,'Two_8wekyb3d8bbwe!B'),(6,'Plain.Desktop.App');"
            "INSERT INTO Notification VALUES(1,1,'badge',CAST('<badge value=\"3\"/>' AS BLOB),0),"
            "(2,2,'toast',CAST('<badge value=\"9\"/>' AS BLOB),0),"
            "(3,3,'badge',CAST('<badge value=\"4\"/>' AS BLOB),1),"
            "(4,4,'badge',CAST('<badge value=\"2\"/>' AS BLOB),0),"
            "(5,5,'badge',CAST('<badge value=\"newMessage\"/>' AS BLOB),NULL),"
            "(6,6,'badge',CAST('<badge value=\"5\"/>' AS BLOB),0);");
    }
    ~Store() { sqlite3_close(db); Remove(); }
    void Run(const char* sql) { Check(sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK, "stand-in store statement"); }
    void Remove() const { for (const auto* suffix : {L"", L"-wal", L"-shm"}) DeleteFileW((path + suffix).c_str()); }
};
unsigned RedPixels(const WidgetBitmap& bitmap) {
    return static_cast<unsigned>(std::count(bitmap.pixels.begin(), bitmap.pixels.end(), 0xffff3b30u));
}
WidgetBitmap Draw(int value, float scale = 1) {
    WidgetCanvas canvas;
    WidgetBitmap bitmap;
    Check(canvas.Begin(120, 120, 96), "badge canvas");
    DrawDockBadge(canvas, {20, 20, 58 * scale, 58 * scale}, scale, value);
    Check(canvas.Finish(bitmap), "badge bitmap");
    return bitmap;
}
}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Check(BadgeValue("<badge value=\"3\"/>") == 3 && BadgeValue("<badge value=\"0\"/>") == NoBadge, "numeric badge");
    Check(BadgeValue("<?xml version=\"1.0\"?><badge version='1' value = '12' />") == 12, "badge attributes in any order and quoting");
    Check(BadgeValue("<badge value=\"99999999999999999999\"/>") == 100, "an oversized count does not overflow");
    Check(BadgeValue("<badge value=\"newMessage\"/>") == DotBadge && BadgeValue("<badge value=\"attention\"/>") == DotBadge, "attention glyphs are a dot");
    for (const auto* none : {"", "<badge/>", "<badge value=\"\"/>", "<badge value=\"none\"/>", "<badge value=\"away\"/>",
                             "<badge value=\"-3\"/>", "<badge value=\"3", "<toast value=\"3\"/>", "<badge othervalue=\"3\"/>"})
        Check(BadgeValue(none) == NoBadge, "no badge for empty, presence or malformed XML");
    Check(BadgeText(1) == "1" && BadgeText(99) == "99" && BadgeText(100) == "99+" && BadgeText(0).empty() && BadgeText(DotBadge).empty(), "badge text");

    const std::string teams = "C:\\Program Files\\WindowsApps\\MSTeams_26334.1708.5530.6563_x64__8wekyb3d8bbwe\\ms-teams.exe";
    Check(DockPackageFamily(teams) == "msteams_8wekyb3d8bbwe", "package family from the install folder");
    Check(DockPackageFamily("C:\\Apps\\ms-teams.exe").empty() && DockPackageFamily("C:\\Program Files\\WindowsApps\\junk\\a.exe").empty() &&
          DockPackageFamily("C:\\Program Files\\WindowsApps\\").empty() && DockPackageFamily({}).empty(), "other programs have no package family");

    Store store;
    const auto counts = ReadDockBadges(store.path);
    Check(counts && *counts == DockBadgeCounts{{"msteams_8wekyb3d8bbwe", 3}, {"two_8wekyb3d8bbwe", 2}},
          "only current badge records of packaged programs are read; a count wins over a dot");
    Check(!ReadDockBadges(store.path + L".missing"), "a missing store is a failed read");
    Check(GetFileAttributesW((store.path + L".missing").c_str()) == INVALID_FILE_ATTRIBUTES, "reading never creates a store");

    {
        unsigned changes = 0;
        DockBadges badges([&] { ++changes; }, store.path);
        Check(badges.Start(GetModuleHandleW(nullptr)), "badges start");
        Check(Eventually([&] { return badges.For(teams) == 3 && changes; }), "the published count reaches the Dock");
        store.Run("UPDATE Notification SET Payload=CAST('<badge value=\"7\"/>' AS BLOB) WHERE HandlerId=1;");
        Check(Eventually([&] { return badges.For(teams) == 7; }), "a new message updates the count");
        badges.SetPaused(true);
        store.Run("UPDATE Notification SET Payload=CAST('<badge value=\"0\"/>' AS BLOB) WHERE HandlerId=1;");
        badges.SetPaused(false);
        Check(Eventually([&] { return badges.For(teams) == NoBadge; }), "reading the messages clears the count after a pause");

        // A program that only flashes its taskbar button, played by this process.
        const HWND source = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        const auto self = dock_sources::WindowProgram(source);
        const HWND receiver = FindWindowW(L"LumeDockBadges", nullptr);
        DWORD owner = 0;
        GetWindowThreadProcessId(receiver, &owner);
        // A running Lume has a receiver too; use this process's own.
        HWND own = owner == GetCurrentProcessId() ? receiver : nullptr;
        for (HWND next = receiver; !own && (next = FindWindowExW(nullptr, next, L"LumeDockBadges", nullptr)) != nullptr;) {
            GetWindowThreadProcessId(next, &owner);
            if (owner == GetCurrentProcessId()) own = next;
        }
        const auto shell = [&](WPARAM event) {
            SendMessageW(own, RegisterWindowMessageW(L"SHELLHOOK"), event, reinterpret_cast<LPARAM>(source));
        };
        Check(own && !self.empty() && badges.For(self) == NoBadge, "a quiet program has no badge");
        const auto before = changes;
        shell(HSHELL_FLASH);
        shell(HSHELL_FLASH);
        Check(badges.For(self) == DotBadge && changes == before + 1, "a flashing program gets one dot");
        shell(HSHELL_RUDEAPPACTIVATED);
        Check(badges.For(self) == NoBadge && changes == before + 2, "activating the program clears the dot");
        shell(HSHELL_FLASH);
        shell(HSHELL_WINDOWDESTROYED);
        Check(badges.For(self) == NoBadge, "closing the flashing window clears the dot");
        DestroyWindow(source);
        badges.Stop();
        badges.Stop();
        Check(badges.Start(GetModuleHandleW(nullptr)), "badges restart after a stop");
    }

    const auto dot = RedPixels(Draw(DotBadge)), one = RedPixels(Draw(1)), many = RedPixels(Draw(100));
    Check(RedPixels(Draw(NoBadge)) == 0, "no badge draws nothing");
    Check(dot > 100 && one > dot && many > one, "a dot, a digit and 99+ grow in that order");
    Check(RedPixels(Draw(1, 1.5f)) > one * 2, "the badge magnifies with its icon");
    {
        const auto bitmap = Draw(1);
        bool inside = true;
        for (std::size_t i = 0; i < bitmap.pixels.size(); ++i)
            if (bitmap.pixels[i] == 0xffff3b30u) inside &= i % bitmap.width >= 49 && i / bitmap.width < 49;
        Check(inside, "the badge stays in the icon's upper-right quarter");
    }
    {
        using lume::dock::Item;
        using lume::dock::Kind;
        std::set<Kind> asked;
        DockWindowPorts ports;
        ports.badge = [&](const Item& item) { asked.insert(item.kind); return 1; };
        ports.slotsName = L"LumeDockBadgesTestSlots";
        DockWindow dock(GetModuleHandleW(nullptr), std::move(ports));
        Check(dock.Show({{Kind::Launchpad, {}, "Launchpad"}, {Kind::Pinned, "C:\\Apps\\a.exe", "A", false, 0},
                         {Kind::Separator, {}, {}}, {Kind::Running, "C:\\Apps\\b.exe", "B", true}}, false), "dock shows");
        Check(asked == std::set<Kind>{Kind::Pinned, Kind::Running}, "pinned and running programs are asked for a badge");
        dock.Stop();
    }
    CoUninitialize();
    if (!failures) std::cout << "dock badges tests passed\n";
    return failures ? 1 : 0;
}
