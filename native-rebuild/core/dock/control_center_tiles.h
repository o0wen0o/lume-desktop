#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace lume::dock {
// Quick-setting tiles the control center can show, in the order the add menu
// lists them. The saved layout is an ordered subset of these ids.
inline constexpr std::array<std::string_view, 7> ControlCenterTileCatalog{
    "wifi", "bluetooth", "hotspot", "airplane", "projection", "energySaver", "nightLight"};
// The four tiles every control center showed before the layout became editable.
std::vector<std::string> DefaultControlCenterTiles();
bool KnownControlCenterTile(std::string_view id) noexcept;
// Known ids, each at most once. An empty layout is valid: the user removed every tile.
bool ValidControlCenterTiles(const std::vector<std::string>& tiles) noexcept;
// Catalog tiles not in `shown`, in catalog order: what the add menu offers.
std::vector<std::string> HiddenControlCenterTiles(const std::vector<std::string>& shown);
// Edit-mode changes. Each returns false and leaves `tiles` unchanged when the
// change does not apply (unknown or duplicate id, index out of range, no-op).
bool AddControlCenterTile(std::vector<std::string>& tiles, std::string_view id);
bool RemoveControlCenterTile(std::vector<std::string>& tiles, std::string_view id);
bool MoveControlCenterTile(std::vector<std::string>& tiles, std::size_t from, std::size_t to);
}  // namespace lume::dock
