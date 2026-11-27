#pragma once
#include <windows.h>
#include "../lume_window_ids.h"

namespace lume {

inline bool IsDesktopHost(HWND window) {
    wchar_t name[64]{};
    GetClassNameW(window, name, ARRAYSIZE(name));
    if (wcscmp(name, L"Progman") != 0 && wcscmp(name, L"WorkerW") != 0) return false;
    DWORD shellProcess = 0, windowProcess = 0;
    GetWindowThreadProcessId(GetShellWindow(), &shellProcess);
    GetWindowThreadProcessId(window, &windowProcess);
    return shellProcess && shellProcess == windowProcess;
}

} // namespace lume
