#pragma once
#include <cstdint>
#include <optional>
#include <vector>

namespace lume::control_center {
// Windows keeps Night light's on/off state in an undocumented CloudStore blob
// (HKCU ...\CloudStore\Store\DefaultAccount\Current\default$windows.data.
// bluelightreduction.bluelightreductionstate, value "Data"):
//   43 42 01 00 0a 02 01 00 2a 06 <5-byte varint: unix seconds>
//   2a 2b 0e <inner length> 43 42 01 00 [10 00 when on] <inner fields> 00 00 00
// Windows applies a write at once, but only when the timestamp moves forward.
// Anything that does not match this layout is refused rather than rewritten.
using Bytes = std::vector<std::uint8_t>;
// nullopt when the blob does not have the expected layout.
std::optional<bool> NightLightOn(const Bytes& blob);
// The blob with Night light switched to `on` and the timestamp moved past
// both its old value and `unixSeconds`. nullopt for an unknown layout.
std::optional<Bytes> WithNightLight(const Bytes& blob, bool on, std::uint64_t unixSeconds);
}  // namespace lume::control_center
