#pragma once
#include <string>
#include <string_view>

namespace lume::dock {
// What a Dock icon's badge shows: nothing, a dot, or a positive unread count.
inline constexpr int NoBadge = 0, DotBadge = -1;
// The badge a program published as Windows badge XML, such as
// <badge value="3"/>. Glyphs that ask for attention become a dot; presence and
// playback glyphs show nothing.
int BadgeValue(std::string_view xml);
// The text inside a count badge, at most "99+"; empty for a dot or no badge.
std::string BadgeText(int value);
}  // namespace lume::dock
