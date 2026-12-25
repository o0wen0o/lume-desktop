#include "platform/windows/power_actions.h"
#include <windows.h>
#include <powrprof.h>
#include <thread>

namespace lume::platform::windows {
namespace {
// Sleeping, shutting down and restarting need this privilege, which is present
// but disabled in a normal user's token.
bool EnableShutdownPrivilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    // AdjustTokenPrivileges succeeds even when it enables nothing; the last error tells.
    const bool enabled = LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid) &&
        AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return enabled;
}
bool Run(PowerAction action) {
    if (action == PowerAction::Lock) return LockWorkStation() != FALSE;
    if (!EnableShutdownPrivilege()) return false;
    if (action == PowerAction::Sleep) return SetSuspendState(FALSE, FALSE, FALSE) != FALSE;
    // The hybrid flag keeps Windows' fast startup for a shutdown, as the Start menu does.
    const UINT flags = action == PowerAction::Restart ? EWX_REBOOT : EWX_SHUTDOWN | EWX_POWEROFF | EWX_HYBRID_SHUTDOWN;
    return ExitWindowsEx(flags, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED) != FALSE;
}
}  // namespace

bool CanSleep() {
    SYSTEM_POWER_CAPABILITIES power{};
    return GetPwrCapabilities(&power) && (power.SystemS1 || power.SystemS2 || power.SystemS3 || power.AoAc);
}
void StartPowerAction(PowerAction action) {
    std::thread([action] { if (!Run(action)) MessageBeep(MB_ICONERROR); }).detach();
}
}  // namespace lume::platform::windows
