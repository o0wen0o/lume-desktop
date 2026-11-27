#include "core/control_center/night_light_state.h"
#include <algorithm>
#include <array>

namespace lume::control_center {
namespace {
constexpr std::array<std::uint8_t, 10> kHeader{0x43, 0x42, 0x01, 0x00, 0x0a, 0x02, 0x01, 0x00, 0x2a, 0x06};
constexpr std::array<std::uint8_t, 3> kInnerTag{0x2a, 0x2b, 0x0e};
constexpr std::array<std::uint8_t, 4> kInnerHeader{0x43, 0x42, 0x01, 0x00};
constexpr std::size_t kStamp = 10, kStampBytes = 5, kTag = 15, kLength = 18, kInner = 19, kFields = 23;
// Bytes outside the inner block: everything before it and the three trailing zeros.
constexpr std::size_t kFrame = kInner + 3;
constexpr std::uint64_t kStampLimit = 1ull << 35;  // what five varint bytes hold

template <std::size_t N> bool Matches(const Bytes& blob, std::size_t at, const std::array<std::uint8_t, N>& expected) {
    return blob.size() >= at + N && std::equal(expected.begin(), expected.end(), blob.begin() + static_cast<std::ptrdiff_t>(at));
}
std::optional<std::uint64_t> Stamp(const Bytes& blob) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < kStampBytes; ++i) {
        const auto byte = blob[kStamp + i];
        // Exactly five bytes: continuation bits on the first four only.
        if (((byte & 0x80) != 0) != (i + 1 < kStampBytes)) return std::nullopt;
        value |= static_cast<std::uint64_t>(byte & 0x7f) << (7 * i);
    }
    return value;
}
bool Known(const Bytes& blob) {
    // The inner length is a one-byte varint and covers the inner block exactly.
    return blob.size() >= kFields + 3 && Matches(blob, 0, kHeader) && Stamp(blob) && Matches(blob, kTag, kInnerTag) &&
           blob[kLength] < 0x80 && blob[kLength] == blob.size() - kFrame && Matches(blob, kInner, kInnerHeader) &&
           std::all_of(blob.end() - 3, blob.end(), [](std::uint8_t byte) { return byte == 0; });
}
bool On(const Bytes& blob) { return blob[kFields] == 0x10 && blob[kFields + 1] == 0x00; }
}  // namespace

std::optional<bool> NightLightOn(const Bytes& blob) {
    if (!Known(blob)) return std::nullopt;
    return On(blob);
}

std::optional<Bytes> WithNightLight(const Bytes& blob, bool on, std::uint64_t unixSeconds) {
    if (!Known(blob)) return std::nullopt;
    Bytes next = blob;
    if (on && !On(blob)) {
        if (blob[kLength] + 2 >= 0x80) return std::nullopt;
        next.insert(next.begin() + kFields, {0x10, 0x00});
        next[kLength] = static_cast<std::uint8_t>(next[kLength] + 2);
    } else if (!on && On(blob)) {
        next.erase(next.begin() + kFields, next.begin() + kFields + 2);
        next[kLength] = static_cast<std::uint8_t>(next[kLength] - 2);
    }
    auto stamp = std::max(unixSeconds, *Stamp(blob) + 1);
    if (stamp >= kStampLimit) return std::nullopt;
    for (std::size_t i = 0; i < kStampBytes; ++i, stamp >>= 7)
        next[kStamp + i] = static_cast<std::uint8_t>((stamp & 0x7f) | (i + 1 < kStampBytes ? 0x80 : 0));
    return next;
}
}  // namespace lume::control_center
