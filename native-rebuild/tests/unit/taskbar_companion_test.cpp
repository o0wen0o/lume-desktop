#include "core/taskbar/companion_preferences.h"
#include "core/taskbar/ime_label.h"
#include <cstdlib>
#include <iostream>
#include <map>

using namespace lume::taskbar::companion;
namespace {
void Check(bool ok, const char* what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; std::exit(1); } }
class Files final : public lume::settings::IFileStore {
public:
    std::map<std::string, std::string> data;
    bool failWrite = false;
    bool Read(const std::string&, std::string&) const override { Check(false, "bounded reads required"); return false; }
    bool ReadBounded(const std::string& p, std::size_t limit, std::string& value) const override {
        const auto it = data.find(p);
        if (it == data.end() || it->second.size() > limit) return false;
        value = it->second; return true;
    }
    bool Exists(const std::string& p) const override { return data.count(p) != 0; }
    bool Write(const std::string& p, const std::string& value) override {
        if (failWrite) return false;
        data[p] = value; return true;
    }
    bool Rename(const std::string& from, const std::string& to) override {
        if (!data.count(from)) return false;
        data[to] = data.at(from); data.erase(from); return true;
    }
    bool Remove(const std::string& p) override { data.erase(p); return true; }
};
void Codec() {
    Preferences value; value.cornerClock = true; value.cornerClockSeconds = true; value.imeIndicator = true; value.imeOffset = 731;
    std::string text;
    Check(Encode(value, text), "encode");
    Preferences decoded;
    Check(Decode(text, decoded) && decoded == value, "round trip");
    Preferences far; far.imeOffset = 1001;
    Check(!Encode(far, text), "encode rejects an offset past the bottom");
    Preferences legacy;
    Check(Decode("{\"version\":1,\"cornerClock\":true,\"imeIndicator\":false,\"imeOffset\":20}", legacy) &&
          legacy.cornerClock && !legacy.cornerClockSeconds && legacy.imeOffset == 20, "files from before the seconds option load");
    for (const char* bad : {
        "{\"version\":1,\"cornerClock\":true,\"imeIndicator\":false}",
        "{\"version\":2,\"cornerClock\":true,\"imeIndicator\":false,\"imeOffset\":1}",
        "{\"version\":1,\"cornerClock\":true,\"cornerClock\":true,\"imeIndicator\":false,\"imeOffset\":1}",
        "{\"version\":1,\"cornerClock\":true,\"imeIndicator\":false,\"imeOffset\":-1}",
        "{\"version\":1,\"cornerClock\":true,\"imeIndicator\":false,\"imeOffset\":1001}",
        "{\"version\":1,\"cornerClock\":1,\"imeIndicator\":false,\"imeOffset\":1}",
        "{\"version\":1,\"cornerClock\":true,\"imeIndicator\":false,\"imeOffset\":1,\"extra\":true}",
        "{\"version\":1,\"cornerClock\":true,\"imeIndicator\":false,\"imeOffset\":1} x", ""}) {
        Preferences out;
        Check(!Decode(bad, out), bad);
    }
}
void Store() {
    Files files;
    PreferencesStore store(files);
    Check(store.Load("c.json").state == LoadState::Fresh, "missing file is fresh");
    Check(store.Load("").state == LoadState::Failed, "an empty path fails");
    Preferences first; first.cornerClock = true;
    Check(store.Save("c.json", first), "first save");
    auto loaded = store.Load("c.json");
    Check(loaded.state == LoadState::Loaded && loaded.value == first, "load saved");
    Preferences second = first; second.imeIndicator = true; second.imeOffset = 10;
    Check(store.Save("c.json", second), "second save");
    Check(files.data.count("c.json.bak") != 0, "previous value kept as backup");
    files.data["c.json"] = "{broken";
    loaded = store.Load("c.json");
    Check(loaded.state == LoadState::Recovered && loaded.value == first, "corrupt file recovers from backup");
    Check(store.Save("c.json", second) && files.data.count("c.json.corrupt") != 0, "corrupt file is quarantined on save");
    files.failWrite = true;
    Check(!store.Save("c.json", first), "write failure is reported");
    files.failWrite = false;
    Check(store.Load("c.json").value == second, "failed save keeps the stored value");
}
void Labels() {
    ImeReading chinese; chinese.primaryLanguage = LanguageChinese; chinese.modeKnown = true; chinese.open = true; chinese.native = true;
    Check(ImeLabel(chinese) == L"中", "Chinese native mode");
    chinese.native = false;
    Check(ImeLabel(chinese) == L"英", "Chinese alphanumeric mode");
    chinese.native = true; chinese.open = false;
    Check(ImeLabel(chinese) == L"英", "a closed IME types alphanumerics");
    chinese.modeKnown = false;
    Check(ImeLabel(chinese) == L"中", "an unanswered Chinese IME shows the layout");
    ImeReading japanese; japanese.primaryLanguage = LanguageJapanese; japanese.modeKnown = true; japanese.open = true; japanese.native = true;
    Check(ImeLabel(japanese) == L"あ", "Japanese kana");
    japanese.open = false;
    Check(ImeLabel(japanese) == L"A", "Japanese direct input");
    ImeReading korean; korean.primaryLanguage = LanguageKorean; korean.modeKnown = true; korean.open = true; korean.native = true;
    Check(ImeLabel(korean) == L"한", "Korean hangul");
    ImeReading english; english.primaryLanguage = 0x09; english.isoName = L"eng"; english.modeKnown = true;
    Check(ImeLabel(english) == L"ENG", "other layouts show their language");
    english.isoName = L"de";
    Check(ImeLabel(english) == L"DE", "two-letter names stay short");
    english.isoName = L"";
    Check(ImeLabel(english) == L"?", "unknown language");
    english.isoName = L"e1g";
    Check(ImeLabel(english) == L"?", "non-letter names are not shown");
}
}  // namespace
int main() {
    Codec();
    Store();
    Labels();
    std::cout << "taskbar companion tests passed\n";
    return 0;
}
