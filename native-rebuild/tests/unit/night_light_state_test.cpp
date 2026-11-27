#include "core/control_center/night_light_state.h"
#include <iostream>

using namespace lume::control_center;
namespace {
int failures = 0;
void Check(bool ok, const char* text) { if (!ok) { std::cerr << "FAIL: " << text << '\n'; ++failures; } }
// Captured from Windows 11 26H2 with Night light off. Its "on" form (10 00 after
// the inner header) was confirmed by writing it and watching the display warm up.
const Bytes off{0x43, 0x42, 0x01, 0x00, 0x0a, 0x02, 0x01, 0x00, 0x2a, 0x06, 0xc8, 0x8e, 0x9c, 0xd8, 0x06, 0x2a, 0x2b, 0x0e, 0x13,
                0x43, 0x42, 0x01, 0x00, 0xd0, 0x0a, 0x02, 0xc6, 0x14, 0xf8, 0xc8, 0xd8, 0xcf, 0xec, 0x9e, 0xdf, 0xee, 0x01, 0x00, 0x00, 0x00, 0x00};
std::uint64_t StampOf(const Bytes& blob) {
    std::uint64_t value = 0;
    for (int i = 0; i < 5; ++i) value |= static_cast<std::uint64_t>(blob[10 + i] & 0x7f) << (7 * i);
    return value;
}
}  // namespace

int main() {
    Check(NightLightOn(off) == false, "a captured off blob reads as off");
    const auto stamp = StampOf(off);
    const auto on = WithNightLight(off, true, stamp + 100);
    Check(on && on->size() == off.size() + 2 && (*on)[18] == 0x15 && (*on)[23] == 0x10 && (*on)[24] == 0x00,
          "switching on inserts 10 00 after the inner header and grows the inner length");
    Check(on && NightLightOn(*on) == true && StampOf(*on) == stamp + 100, "the on blob reads as on with the new timestamp");
    const auto back = on ? WithNightLight(*on, false, stamp + 50) : std::nullopt;
    Check(back && NightLightOn(*back) == false && back->size() == off.size() && StampOf(*back) == stamp + 101,
          "switching off restores the layout and never moves the timestamp backwards");
    if (back) {
        auto same = *back;
        for (int i = 10; i < 15; ++i) same[i] = off[i];
        Check(same == off, "off, on, off round-trips every byte except the timestamp");
    }
    const auto again = WithNightLight(off, false, 0);
    Check(again && NightLightOn(*again) == false && StampOf(*again) == stamp + 1,
          "writing the current state still advances the timestamp so Windows applies it");

    auto badHeader = off; badHeader[0] = 0x44;
    auto badLength = off; badLength[18] = 0x14;
    auto badStamp = off; badStamp[14] = 0x86;
    auto badTail = off; badTail.back() = 0x01;
    const Bytes tooShort(off.begin(), off.begin() + 20);
    const Bytes* unknown[]{&badHeader, &badLength, &badStamp, &badTail, &tooShort};
    for (const auto* blob : unknown)
        Check(!NightLightOn(*blob).has_value() && !WithNightLight(*blob, true, stamp + 1).has_value(),
              "an unknown layout is refused, not rewritten");

    if (failures) return 1;
    std::cout << "night light state passed\n";
    return 0;
}
