#pragma once
#include "core/dock/dock_badge.h"
#include "platform/windows/widget_ui/widget_canvas.h"
#include <algorithm>
#include <string>

namespace lume::platform::windows {
// Draws an unread badge over the upper-right corner of a Dock icon. `scale` is
// the icon's magnification: the badge is laid out once at rest size and scaled
// with the icon, so hovering does not lay out text at a new size every frame.
inline void DrawDockBadge(WidgetCanvas& canvas, WidgetRect icon, float scale, int value) {
    if (value == dock::NoBadge || scale <= 0) return;
    constexpr float Height = 22, DotSize = 14, FontSize = 13, SidePadding = 6, Overhang = 4;
    constexpr std::uint32_t Red = 0xff3b30;
    const auto count = dock::BadgeText(value);
    const std::wstring text(count.begin(), count.end());
    const float height = text.empty() ? DotSize : Height;
    const float width = text.empty() ? DotSize
                                     : std::max(Height, canvas.MeasureText(text, FontSize, WidgetTextWeight::Semibold) + SidePadding * 2);
    canvas.Offset((icon.x + icon.width) / scale + Overhang - width, icon.y / scale - Overhang);
    canvas.Scale(scale);
    canvas.Rounded({0, 0, width, height}, height / 2, Red);
    if (!text.empty())
        canvas.Text(text, {0, 0, width, height}, FontSize, 0xffffff, 1, WidgetTextWeight::Semibold, WidgetTextAlign::Center);
    canvas.Offset(0, 0);
    canvas.Scale(1);
}
}  // namespace lume::platform::windows
