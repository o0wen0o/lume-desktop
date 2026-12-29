#pragma once
#include "core/dock/dock_model.h"
#include <windows.h>
#include <string>
#include <vector>

namespace lume::platform::windows::dock_sources {
// Case-insensitive path identity and NFKC lowercase search keys.
std::string PathKey(std::string_view);
std::string SearchKey(std::string_view);
bool IsWindowsSettings(const std::string& path);
// Files and folders on the user and public desktops, excluding hidden and
// system entries such as desktop.ini. Paths are normalized UTF-8.
std::vector<std::string> DesktopPaths();
// Program shortcuts in the user and all-users Start menu, subfolders included:
// .lnk files that start a program (not uninstallers, documents or web pages)
// and ClickOnce .appref-ms entries, one per display name. Paths are normalized UTF-8.
std::vector<std::string> StartMenuPaths();
// The program a shortcut starts, or the path itself for anything else.
std::string ShortcutTarget(const std::string& path);
// Programs with a taskbar-style window (visible, unowned, not a tool window,
// not cloaked), excluding this process and Explorer's shell windows.
std::vector<dock::RunningApp> RunningApps();
// Restores and focuses the program's windows; a program already in front is
// minimized, and one with several windows cycles through all of them in the
// order of ProgramWindowsFor. Returns false
// when the program has no window (the caller starts it instead).
bool ActivateProgram(const std::string& executable, bool animateActivation = false);
// Asks every taskbar-style window of the program to close, as its title-bar
// close button does; the program may still ask to save first.
bool CloseProgram(const std::string& executable);
// Asks one window to close the same way.
bool CloseProgramWindow(std::uint64_t handle);
// The program's taskbar-style windows, and how many of them this process can
// close: Windows drops a close request to a program run as administrator.
struct ProgramWindowCount { std::size_t open = 0, closable = 0; };
ProgramWindowCount ProgramWindowsOpen(const std::string& executable);
bool CanCloseProgramWindow(std::uint64_t handle);
// The program that owns a window, as a normalized path; empty when unknown.
std::string WindowProgram(HWND window);
// Taskbar-style windows in first-seen order, each marked minimized or not.
std::vector<dock::ProgramWindow> ProgramWindows();
std::vector<dock::ProgramWindow> ProgramWindowsFor(const std::string& executable);
// The window after `current` in that order, wrapping around; 0 when `current`
// is not one of the program's windows.
std::uint64_t NextProgramWindow(const std::string& executable, std::uint64_t current);
// Restores and focuses a window; a window already in front is minimized.
bool ActivateWindow(std::uint64_t handle, bool animateActivation = false);
// Selecting a preview always restores/focuses; it never toggles minimization.
bool FocusWindow(std::uint64_t handle);
// True when `path` is the Recycle Bin, or a shortcut to it.
bool IsRecycleBin(const std::string& path);
// Moves files and folders to the Recycle Bin with the shell's own progress
// and confirmation behaviour. Returns false when nothing was recycled.
bool Recycle(HWND owner, const std::vector<std::string>& paths);
// Registers the desktop and Start menu folders for shell change notifications to `window`.
ULONG WatchDesktop(HWND window, UINT message);
void StopWatching(ULONG registration);
}  // namespace lume::platform::windows::dock_sources
