#pragma once
#include <cwctype>
#include <string>

namespace lume::taskbar::companion {
// Primary language identifiers (the low 10 bits of a Windows LANGID).
constexpr unsigned LanguageChinese = 0x04, LanguageJapanese = 0x11, LanguageKorean = 0x12;

// What the foreground input context reports. modeKnown is false when the
// focused window's input method could not be queried (no IME window, or the
// owning thread did not answer in time).
struct ImeReading {
    unsigned primaryLanguage = 0;
    bool modeKnown = false;
    bool open = false;    // IME open status.
    bool native = false;  // Conversion mode includes IME_CMODE_NATIVE.
    std::wstring isoName; // ISO 639-2 language name, for example "eng".
};
inline bool operator==(const ImeReading& a, const ImeReading& b) {
    return a.primaryLanguage == b.primaryLanguage && a.modeKnown == b.modeKnown && a.open == b.open &&
           a.native == b.native && a.isoName == b.isoName;
}
inline bool operator!=(const ImeReading& a, const ImeReading& b) { return !(a == b); }

// Chinese, Japanese and Korean input methods switch between a native and an
// alphanumeric mode; the indicator shows that mode. Other layouts show their
// language, the way the Windows taskbar does ("ENG", "DEU").
inline bool NativeMode(const ImeReading& r) { return !r.modeKnown || (r.open && r.native); }
inline std::wstring ImeLabel(const ImeReading& r) {
    if (r.primaryLanguage == LanguageChinese) return NativeMode(r) ? L"中" : L"英";
    if (r.primaryLanguage == LanguageJapanese) return NativeMode(r) ? L"あ" : L"A";
    if (r.primaryLanguage == LanguageKorean) return NativeMode(r) ? L"한" : L"A";
    std::wstring label;
    for (const wchar_t c : r.isoName) {
        if (label.size() == 3) break;
        if (!std::iswalpha(c)) return L"?";
        label.push_back(static_cast<wchar_t>(std::towupper(c)));
    }
    return label.empty() ? L"?" : label;
}
}  // namespace lume::taskbar::companion
