#include "core/dock/control_center_tiles.h"
#include <algorithm>

namespace lume::dock {
std::vector<std::string> DefaultControlCenterTiles() {
    return {std::string(ControlCenterTileCatalog[0]), std::string(ControlCenterTileCatalog[1]),
            std::string(ControlCenterTileCatalog[2]), std::string(ControlCenterTileCatalog[3])};
}

bool KnownControlCenterTile(std::string_view id) noexcept {
    return std::find(ControlCenterTileCatalog.begin(), ControlCenterTileCatalog.end(), id) != ControlCenterTileCatalog.end();
}

bool ValidControlCenterTiles(const std::vector<std::string>& tiles) noexcept {
    if (tiles.size() > ControlCenterTileCatalog.size()) return false;
    for (std::size_t i = 0; i < tiles.size(); ++i) {
        if (!KnownControlCenterTile(tiles[i])) return false;
        if (std::find(tiles.begin(), tiles.begin() + static_cast<std::ptrdiff_t>(i), tiles[i]) != tiles.begin() + static_cast<std::ptrdiff_t>(i))
            return false;
    }
    return true;
}

std::vector<std::string> HiddenControlCenterTiles(const std::vector<std::string>& shown) {
    std::vector<std::string> hidden;
    for (const auto id : ControlCenterTileCatalog)
        if (std::find(shown.begin(), shown.end(), id) == shown.end()) hidden.emplace_back(id);
    return hidden;
}

bool AddControlCenterTile(std::vector<std::string>& tiles, std::string_view id) {
    if (!KnownControlCenterTile(id) || std::find(tiles.begin(), tiles.end(), id) != tiles.end()) return false;
    tiles.emplace_back(id);
    return true;
}

bool RemoveControlCenterTile(std::vector<std::string>& tiles, std::string_view id) {
    const auto found = std::find(tiles.begin(), tiles.end(), id);
    if (found == tiles.end()) return false;
    tiles.erase(found);
    return true;
}

bool MoveControlCenterTile(std::vector<std::string>& tiles, std::size_t from, std::size_t to) {
    if (from >= tiles.size() || to >= tiles.size() || from == to) return false;
    auto moved = std::move(tiles[from]);
    tiles.erase(tiles.begin() + static_cast<std::ptrdiff_t>(from));
    tiles.insert(tiles.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
    return true;
}
}  // namespace lume::dock
