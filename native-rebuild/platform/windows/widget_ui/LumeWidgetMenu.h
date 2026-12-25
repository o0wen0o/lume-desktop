#pragma once
#include <windows.h>
#include <string>
#include <vector>

class LumeWidgetMenu
{
public:
	// 共用 Windows 原生菜单交互；返回命令由调用方处理，0 为取消。
	// ShowActions: 10 恢复默认，11 打开设置，其余命令保持调用方约定。
	static UINT ShowActions(HWND owner, POINT position, bool canRefresh, bool canCreate, bool compact = false, bool list = false, bool frosted = false, bool canMaterial = false, bool locked = false, bool canCalendarTheme = false, int calendarTheme = 0, bool solid = false);
	static UINT Show(HWND owner, POINT position, int x, int y,
		int scalePercent, bool locked, int timeStyle = 0);
    // Radial popup has no draggable position; command 13 opens shortcut settings.
	static UINT ShowRadial(HWND owner, POINT position, bool frosted);
    static constexpr UINT OrganizerRemoveIcon=13, OrganizerDeleteIcon=14;
    static UINT ShowOrganizer(HWND, POINT, bool collapsed, bool list, bool frosted, bool locked,
                              bool item = false, bool canDelete = false);
    // 50 edit, 51 delete, 52 new task, 53 new checklist; other widget commands unchanged.
    static UINT ShowTodayTodo(HWND, POINT, bool item, bool writable, bool canCreate, bool frosted, bool locked, bool solid = false);
    // Performance widget: 80 opens Task Manager, 8/9 material, then the shared
    // 11 settings, 12 lock, 10 reset, 1 close.
    static constexpr UINT PerformanceTaskManager=80;
    static UINT ShowPerformance(HWND owner, POINT position, bool frosted, bool locked);
    static UINT ShowNotes(HWND owner, POINT position, bool frosted, bool locked);
    enum DockSystemCommand : UINT { AddStartMenu = 60, AddThisPC, AddRecycleBin, AddControlPanel, AddNetwork, AddUserFolder };
    // Dock background: Dock-wide actions only. 40 new collection, material
    // submenu (adds "无", command 7, for a Dock without glass), system icons,
    // 11 settings, 1 close Dock.
    static UINT ShowDock(HWND owner, POINT position, bool frosted, bool none = false, bool startPinned = true);
    // Dock icon: only actions on that icon, never Dock-wide settings.
    // 22 open location, 20 pin, 21 remove from Dock, 24 close. `windows` is how
    // many windows the close closes: 0 hides it, 1 "关闭窗口", more "关闭所有窗口".
    // When none of them can be closed (a program run as administrator), the
    // close row is disabled and reads "需要管理员权限才能关闭".
    static UINT ShowDockIcon(HWND owner, POINT position, bool reveal, bool pin, bool remove, std::size_t windows,
                             bool closable = true);
    // Dynamic island: 8/9 material, 7 none, 11 settings, 12 countdown edit, 1 close.
    static UINT ShowIsland(HWND owner, POINT position, bool frosted, bool none, bool editCountdown);
    // Launchpad item: 20 pin, 21 unpin, 22 open location, 23 remove from launchpad,
    // 42 remove from collection.
    static UINT ShowDockItem(HWND owner, POINT position, bool pinned, bool removable, bool inCollection = false);
    // Launchpad add button: a single "add files" entry plus "new collection",
    // followed by a small file/folder choice for the add entry.
    static UINT ShowLaunchpadAdd(HWND owner, POINT position);
    static UINT ShowLaunchpadAddKind(HWND owner, POINT position);
    enum PowerCommand : UINT { PowerLock = 70, PowerSleep, PowerShutDown, PowerRestart };
    // Launchpad power button. `corner` is the menu's bottom right corner, so it
    // opens above the button. Sleep is left out on a PC that cannot sleep.
    static UINT ShowPower(HWND owner, POINT corner, bool canSleep);
    // Launchpad collection tile: 40 rename, 41 delete (contents return to the grid).
    static UINT ShowLaunchpadCollection(HWND owner, POINT position, bool dockActions = false, bool pinned = false);
	struct Action { std::wstring label; UINT command=0; bool enabled=true; };
	// Application menus are explicitly invoked tools (for example the tray),
	// independent of desktop-widget visibility and fullscreen suppression.
	enum class Scope { Desktop, Application };
	// Compact text-only layout for short menus such as the application tray.
	static UINT ShowItems(HWND owner, POINT position, const std::vector<Action>& items, bool compact = false,
		Scope scope = Scope::Desktop);
	// Audio spectrum: 30 + style index, IDM_LUME_WIDGET_SIZE_FIRST.. for 50..300%,
	// shared position commands, then 11 settings, 12 lock, 10 reset, 1 close.
	static UINT ShowSpectrum(HWND owner, POINT position, int style, int scalePercent, bool locked, int x, int y);
};
