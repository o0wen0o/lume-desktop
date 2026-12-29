#include "core/dock/dock_badge.h"
#include <algorithm>

namespace lume::dock {
namespace {
constexpr int MaxCount = 99;
constexpr std::string_view Space = " \t\r\n";
std::string_view Attribute(std::string_view xml, std::string_view name) {
    const auto element = xml.find("<badge");
    if (element == std::string_view::npos) return {};
    xml = xml.substr(element, xml.find('>', element) - element);
    for (auto at = xml.find(name); at != std::string_view::npos; at = xml.find(name, at + 1)) {
        if (Space.find(xml[at - 1]) == std::string_view::npos) continue;
        const auto equals = xml.find_first_not_of(Space, at + name.size());
        if (equals == std::string_view::npos || xml[equals] != '=') continue;
        const auto open = xml.find_first_not_of(Space, equals + 1);
        if (open == std::string_view::npos || (xml[open] != '"' && xml[open] != '\'')) return {};
        const auto close = xml.find(xml[open], open + 1);
        return close == std::string_view::npos ? std::string_view{} : xml.substr(open + 1, close - open - 1);
    }
    return {};
}
}  // namespace

int BadgeValue(std::string_view xml) {
    const auto value = Attribute(xml, "value");
    if (value.empty()) return NoBadge;
    if (std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        int count = 0;
        // Everything above the maximum reads "99+", so large counts need no exact value.
        for (const char c : value) count = std::min(count * 10 + (c - '0'), MaxCount + 1);
        return count;
    }
    for (const auto glyph : {"newMessage", "attention", "alert", "alarm", "error", "activity"})
        if (value == glyph) return DotBadge;
    return NoBadge;
}

std::string BadgeText(int value) {
    if (value <= 0) return {};
    return value > MaxCount ? std::to_string(MaxCount) + "+" : std::to_string(value);
}
}  // namespace lume::dock
