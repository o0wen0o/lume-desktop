#pragma once

namespace lume::platform::windows {
enum class PowerAction { Lock, Sleep, ShutDown, Restart };
bool CanSleep();
// Runs off the calling thread, because sleeping returns only after the PC wakes.
// Shutting down and restarting let programs with unsaved work object, as the
// Start menu does. Beeps when Windows refuses the action.
void StartPowerAction(PowerAction);
}  // namespace lume::platform::windows
