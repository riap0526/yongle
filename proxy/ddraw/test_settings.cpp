// Offline test of the settings model (core/settings + core/config; no DLL, no game): loading the settings file,
// checking values, applying requested changes through callbacks, Restart items, and saving changes back without
// touching anything else in the file (written to a temporary file first; a failed save leaves the file alone).
// The file used is the core's neutral engine.ini next to this exe (no game is set; core/game.h).
// A callback that faults (core/diag guard): the value goes back, the earlier callbacks get the old value again,
// nothing is saved, and later changes of that item are refused while the others still apply.
#include "core/config.h"
#include "core/diag/guard.h"
#include "core/game.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/settings/settings.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace cs = core::settings;

namespace {

int g_failures = 0;
wchar_t g_path[MAX_PATH];

void Check(bool ok, const char *what)
{
    std::printf("%-64s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

std::string ReadAll()
{
    std::string s;
    if (FILE *f = _wfopen(g_path, L"rb")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
        std::fclose(f);
    }
    return s;
}

void WriteAll(const std::string &s)
{
    FILE *f = _wfopen(g_path, L"wb");
    std::fwrite(s.data(), 1, s.size(), f);
    std::fclose(f);
}

std::string Read(const std::wstring &path)
{
    std::string s;
    if (FILE *f = _wfopen(path.c_str(), L"rb")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
        std::fclose(f);
    }
    return s;
}

bool There(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// The file as another program has it open.
HANDLE Hold(const std::wstring &path, DWORD access, DWORD share)
{
    return CreateFileW(path.c_str(), access, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

DWORD WINAPI LetGo(void *h)
{
    Sleep(300);
    CloseHandle(h);
    return 0;
}

DWORD WINAPI LetGoSoon(void *h)
{
    Sleep(50);
    CloseHandle(h);
    return 0;
}

int g_told = 0;
void Told()
{
    ++g_told;
}

std::string Value(const char *section, const char *key)
{
    char v[cs::kValueSize];
    cs::Value(cs::Find(section, key), v, sizeof(v));
    return v;
}

int g_smoothCalls = 0;
std::string g_smoothLast;
bool OnSmooth(int, const char *v, bool initial)
{
    if (!initial) {
        ++g_smoothCalls;
        g_smoothLast = v;
    }
    return true;
}

bool FaultOn250(int, const char *v, bool initial)
{
    if (!initial && std::strcmp(v, "250") == 0) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    return true;
}

bool Refuse(int, const char *, bool initial)
{
    return initial; // "cannot change while the game runs"
}

// The game's name inside a sentence: the language's own where the sentence is translated, else the English one.
const char *g_name = nullptr; // what the language has for product.name; nullptr: nothing that can be used
void ProductName(const std::string &product, int registered)
{
    using core::lang::Str;
    static const Str name{"product.name", core_game()->product}, sentence{"t.sentence", "{product} saved {0}"},
        plain{"t.other", "{product} loaded"};
    const auto lookup = core::lang::g_lookup.load();
    core::lang::g_lookup.store([](const Str &s) -> const char * {
        return std::strcmp(s.key, "setting.names.test.name") == 0   ? "De map van {product}"
               : std::strcmp(s.key, "t.sentence") == 0              ? "Bewaard door {product}: {0}"
               : std::strcmp(s.key, "product.name") == 0 && g_name ? g_name
                                                                     : s.english;
    });
    g_name = "Naam";
    Check(cs::GameNames(sentence) == "Bewaard door " + product + ": {0}", "name: the game gave none: the English one");
    cs::SetProductName(name);
    Check(cs::GameNames(sentence) == "Bewaard door Naam: {0}", "name: the language's, in a translated sentence");
    Check(cs::GameNames(plain) == product + " loaded", "name: a sentence that stays English keeps the English one");
    Check(cs::GameNames(core::lang::Tr(sentence)) == "Bewaard door " + product + ": {0}",
          "name: the text alone (a folder's): the English one");
    Check(cs::GameNames(core::lang::Tr(sentence), sentence.english) == "Bewaard door Naam: {0}" &&
              cs::GameNames(plain.english, plain.english) == product + " loaded",
          "name: the text and its English: the same as with both in one");
    Check(cs::Label(registered) == "De map van " + product, "name: a registered text (a folder's): the English one");
    char same[] = "{product} loaded"; // a translation that says the same as the English, at another address
    Check(cs::GameNames(same, plain.english) == product + " loaded", "name: a translation in English: the English one");
    g_name = nullptr;
    Check(cs::GameNames(sentence) == "Bewaard door " + product + ": {0}", "name: the language has none: the English one");
    core::lang::g_lookup.store(lookup);
}

// A setting's texts in a language: asked for by section, key and part, the game's names filled in after the translation
// was chosen. What was registered keeps its English and its pointers (the panel and other threads hold on to them).
std::string g_askedKey, g_askedEnglish;
void Translations()
{
    cs::Item it{};
    it.section = "names";
    it.key = "test";
    it.label = "{product}'s size";
    it.help = "Written to {ini}.";
    it.unit = "px";
    it.type = cs::Type::Bool;
    it.defaultValue = "on";
    const int i = cs::Register(it);
    const std::string product = core_game()->product, ini = core_game()->ini_file_utf8;
    Check(i >= 0 && cs::Label(i) == product + "'s size" && cs::Help(i) == "Written to " + ini + "." && cs::Unit(i) == "px",
          "texts: no language: the English, the game's names filled in");
    const char *const label = cs::Get(i).label, *const help = cs::Get(i).help;
    const std::string english = label;
    core::lang::g_lookup.store([](const core::lang::Str &s) -> const char * {
        g_askedKey = s.key;
        g_askedEnglish = s.english;
        return std::strcmp(s.key, "setting.names.test.name") == 0 ? "La taille de {product} \xc3\xa9" : s.english;
    });
    Check(cs::Label(i) == "La taille de " + product + " \xc3\xa9", "texts: a translation, the game's name in its place");
    Check(g_askedKey == "setting.names.test.name" && g_askedEnglish == "{product}'s size",
          "texts: asked for with the English as it was registered");
    Check(cs::Help(i) == "Written to " + ini + "." && g_askedKey == "setting.names.test.help", "texts: the help's key");
    cs::Unit(i);
    Check(g_askedKey == "setting.names.test.unit", "texts: the unit's key");
    Check(cs::Get(i).label == label && cs::Get(i).help == help && english == label,
          "texts: the pointers given out before the language stay, with the English");
    ProductName(product, i);
    core::lang::g_lookup.store(nullptr);
    Check(cs::Label(i) == english && cs::Get(i).label == label, "texts: back to English");
    Check(cs::Label(-1).empty() && cs::Help(100000).empty(), "texts: no such setting: none");

    // What the game calls its missions; a game that does not say so has missions.
    const core_game_info *const before = core_game();
    core_game_info game = *before;
    core_game_set(&game);
    game.a_mission = nullptr;
    Check(cs::GameNames("At the start of {a_mission}.") == "At the start of a mission.", "texts: a mission");
    game.a_mission = "an episode";
    Check(cs::GameNames("At the start of {a_mission}.") == "At the start of an episode.", "texts: ... as the game calls it");
    core_game_set(before);
}

} // namespace

int main()
{
    DWORD n = GetModuleFileNameW(nullptr, g_path, MAX_PATH);
    while (n > 0 && g_path[n - 1] != L'\\') --n;
    wcscpy(g_path + n, core_game()->ini_file); // no game set: the core's neutral engine.ini

    const std::string original = "; my settings\r\n"
                                 "[video]\r\n"
                                 "present = display\r\n"
                                 "scale = 125   ; I like this one\r\n"
                                 "resolution = scaled\r\n"
                                 "my_own_key = 7\r\n"
                                 "\r\n"
                                 "[gameplay]\r\n"
                                 "smooth_scroll = on\r\n"
                                 "\r\n"
                                 "[later]\r\n"
                                 "future = yes\r\n";
    WriteAll(original);
    core::diag::InstallExceptionLog();
    core_config_load(nullptr); // the file next to this exe
    const core_config *cfg = core_config_get();
    Check(cfg->present == CORE_PRESENT_DISPLAY && cfg->scale_percent == 125 && cfg->resolution == CORE_RESOLUTION_SCALED,
          "loaded: typed values (present, scale, resolution)");
    Check(cfg->panel_key_vk == 0x2D && cfg->panel_scale_percent == 0 && cfg->high_resolution_timer,
          "defaults for keys not in the file (panel_key Insert, panel_scale auto)");
    Check(cfg->renderer == 0 && Value("video", "renderer") == "auto", "renderer: auto by default");

    int smooth = cs::Find("gameplay", "smooth_scroll");
    cs::OnChange(smooth, &OnSmooth);
    cs::Request(smooth, "off", true);
    cs::RunPending();
    Check(g_smoothCalls == 1 && g_smoothLast == "off" && cfg->smooth_scroll == 0,
          "Live item: callback called, typed value updated");
    std::string want = original;
    want.replace(want.find("smooth_scroll = on"), 18, "smooth_scroll = off");
    Check(ReadAll() == want, "saved: only that value changed (comments, unknown keys kept)");
    Check(GetFileAttributesW((std::wstring(g_path) + L".tmp").c_str()) == INVALID_FILE_ATTRIBUTES,
          "no temporary file left behind");

    cs::Request(cs::Find("video", "scale"), "133", true); // not a step of 5
    cs::Request(cs::Find("video", "present"), "fast", true);
    cs::RunPending();
    Check(Value("video", "scale") == "125" && Value("video", "present") == "display" && ReadAll() == want,
          "invalid values dropped, file unchanged");

    cs::Request(cs::Find("video", "scale"), "150", true);
    cs::RunPending();
    want.replace(want.find("scale = 125   ;"), 15, "scale = 150   ;");
    Check(ReadAll() == want && cfg->scale_percent == 150, "inline comment after a changed value kept");

    int panelScale = cs::Find("ui", "panel_scale");
    cs::Request(panelScale, "120", true);
    cs::RunPending();
    want += "\r\n[ui]\r\npanel_scale = 120\r\n";
    Check(ReadAll() == want && cfg->panel_scale_percent == 120, "key of a missing section: section added at the end");

    int backend = cs::Find("video", "backend");
    cs::Request(backend, "system", true);
    cs::RunPending();
    Check(cs::RestartPending(backend) && cfg->backend == CORE_BACKEND_EMULATED && Value("video", "backend") == "system",
          "Restart item: saved and pending; the running value stays in effect");
    cs::Request(backend, "emulated", true);
    cs::RunPending();
    Check(!cs::RestartPending(backend), "Restart item back to its start-up value: not pending");

    int timer = cs::Find("timing", "high_resolution_timer");
    cs::OnChange(timer, &Refuse);
    cs::Request(timer, "off", true);
    cs::RunPending();
    Check(cs::RestartPending(timer), "Live item whose callback refuses: waits for a restart");

    // A re-layout waiting for "keep" (save = false) is not written when another item is saved in the same batch, and
    // a revert leaves the file as it was; "keep" (RequestSave) writes it. (Found in testing: restore
    // defaults saved the unconfirmed resolution together with present.)
    {
        std::string before = ReadAll();
        int res = cs::Find("video", "resolution");
        cs::Request(res, "1920x1080", false);
        cs::Request(cs::Find("video", "present"), "cap60", true);
        cs::RunPending();
        std::string mid = ReadAll();
        Check(mid.find("resolution = scaled") != std::string::npos && mid.find("present = cap60") != std::string::npos &&
                  cfg->resolution_w == 1920,
              "unconfirmed re-layout value not saved with another item");
        cs::Request(res, "scaled", false); // revert
        cs::RunPending();
        Check(ReadAll() == mid && cfg->resolution == CORE_RESOLUTION_SCALED, "revert: file unchanged");
        cs::Request(res, "2560x1440", false);
        cs::RequestSave(); // keep
        cs::RunPending();
        Check(ReadAll().find("resolution = 2560x1440") != std::string::npos, "keep: the confirmed value is saved");
        cs::Request(res, "scaled", true);
        cs::Request(cs::Find("video", "present"), "display", true);
        cs::RunPending();
        Check(ReadAll() == before, "back to the earlier values: same file as before");
    }

    // A window's place on a monitor left of or above the main one is negative; other numbers never are.
    {
        const std::string before = ReadAll();
        const int x = cs::Find("video", "window_x"), y = cs::Find("video", "window_y");
        cs::Request(x, "-1500", true);
        cs::Request(y, "-8", true);
        cs::RunPending();
        Check(cfg->window_x == -1500 && cfg->window_y == -8 && Value("video", "window_x") == "-1500" &&
                  ReadAll().find("window_x = -1500") != std::string::npos,
              "a window's place left of and above the main monitor: taken and saved");
        char out[16];
        Check(cs::Normalize(x, "-32000", out, sizeof(out)) && !cs::Normalize(x, "-32001", out, sizeof(out)) &&
                  !cs::Normalize(x, "-", out, sizeof(out)) && !cs::Normalize(x, "--8", out, sizeof(out)) &&
                  !cs::Normalize(x, "- 8", out, sizeof(out)) && cs::Normalize(x, "-0", out, sizeof(out)) &&
                  std::strcmp(out, "0") == 0,
              "negative numbers: the limit; a sign alone, two of them or a space after it is no number");
        Check(!cs::Normalize(cs::Find("video", "window_width"), "-1200", out, sizeof(out)) &&
                  !cs::Normalize(panelScale, "-100", out, sizeof(out)),
              "... and not where the smallest value is not negative");
        cs::Request(x, "center", true);
        cs::Request(y, "center", true);
        cs::RunPending();
        Check(cfg->window_x == CORE_WINDOW_CENTER && cfg->window_y == CORE_WINDOW_CENTER, "back to the center");
        WriteAll(before);
    }

    // Edited by hand while the game runs: a save keeps the user's newer lines and only writes what differs.
    std::string edited = ReadAll() + "; added by hand\r\n";
    WriteAll(edited);
    cs::Request(smooth, "on", true);
    cs::RunPending();
    std::string afterHand = edited;
    afterHand.replace(afterHand.find("smooth_scroll = off"), 19, "smooth_scroll = on");
    Check(ReadAll() == afterHand, "changes by hand since start-up kept");

    // Read-only file: the save fails, the file stays as it was.
    SetFileAttributesW(g_path, FILE_ATTRIBUTE_READONLY);
    cs::Request(smooth, "off", true);
    cs::RunPending();
    char result[160];
    cs::LastSaveResult(result, sizeof(result));
    Check(std::strstr(result, "could not save") != nullptr && ReadAll() == afterHand,
          "read-only file: save fails, reported, file unchanged");
    SetFileAttributesW(g_path, FILE_ATTRIBUTE_NORMAL);

    // A new file when there is none.
    DeleteFileW(g_path);
    cs::Request(panelScale, "200", true);
    cs::RunPending();
    std::string fresh = ReadAll();
    Check(fresh.find("[ui]\r\npanel_scale = 200\r\n") != std::string::npos &&
              fresh.find("smooth_scroll = off") != std::string::npos,
          "no file: created with the values that differ from the defaults");

    // A callback that faults: the value goes back, nothing is saved, the item can no longer be changed.
    cs::OnChange(panelScale, &FaultOn250);
    cs::Request(panelScale, "250", true);
    cs::RunPending();
    Check(Value("ui", "panel_scale") == "200" && cfg->panel_scale_percent == 200 && ReadAll() == fresh,
          "callback faults: old value back (typed view too), nothing saved");
    cs::Request(panelScale, "150", true);
    cs::Request(smooth, "on", true);
    cs::RunPending();
    Check(Value("ui", "panel_scale") == "200" && Value("gameplay", "smooth_scroll") == "on" && cfg->smooth_scroll,
          "afterwards that item is refused, other items still apply");

    // A renamed value (framed -> scaled): taken as its new name and written anew in its place, the comment after
    // it kept; the file as it was in engine.ini.bak.
    {
        static const char *const looks[] = {"scaled", "scaled_black"};
        cs::Register(cs::Item{"test", "look", "Look", "", cs::Type::Choice, "scaled", cs::Effect::Live, false, false, 0, 0,
                              0, nullptr, looks, nullptr, 2});
        cs::RenameValue("test", "look", "black", "scaled_black");
        const std::string old = "[test]\r\nlook = Black   ; mine\r\n";
        WriteAll(old);
        cs::Load(g_path);
        const std::wstring bakPath = std::wstring(g_path) + L".bak";
        std::string bak;
        if (FILE *f = _wfopen(bakPath.c_str(), L"rb")) {
            char buf[256];
            size_t got;
            while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) bak.append(buf, got);
            std::fclose(f);
        }
        Check(Value("test", "look") == "scaled_black" && ReadAll() == "[test]\r\nlook = scaled_black   ; mine\r\n" &&
                  bak == old,
              "renamed value: new name in effect and in the file, old file in .bak");
        DeleteFileW(bakPath.c_str());
        cs::Load(g_path);
        Check(Value("test", "look") == "scaled_black" &&
                  GetFileAttributesW(bakPath.c_str()) == INVALID_FILE_ATTRIBUTES,
              "renamed value: nothing to do the next time");
    }

    // A key setting with two keys (the second the alternative): canonical spelling, both in the typed view; the same
    // key twice is not a value.
    {
        const int panelKey = cs::Find("ui", "panel_key");
        cs::Request(panelKey, "insert ,ctrl+f12", true);
        cs::RunPending();
        Check(Value("ui", "panel_key") == "Insert, Ctrl+F12" && cfg->panel_key_vk == 0x2D && cfg->panel_key2_vk == 0x7B &&
                  cfg->panel_key2_mods == 1,
              "two keys: canonical, both in the typed view");
        cs::Request(panelKey, "Insert, Insert", true);
        cs::RunPending();
        Check(Value("ui", "panel_key") == "Insert, Ctrl+F12", "the same key twice: dropped");
        cs::Request(panelKey, "Insert", true);
        cs::RunPending();
        Check(Value("ui", "panel_key") == "Insert" && cfg->panel_key2_vk == 0, "back to one key: no alternative");
        cs::Request(panelKey, "", true);
        cs::RunPending();
        Check(Value("ui", "panel_key") == "" && cfg->panel_key_vk == 0, "no key at all: empty");
        cs::Request(panelKey, "Insert", true);
        cs::RunPending();
    }

    // Moved settings ([display] -> [video], [sound] -> [audio], china_map -> empire_map): the old lines'
    // values taken for the new settings (with the new setting's renamed values), the old lines replaced in the file; a
    // new line already in the file wins over an old one; old unknown keys stay where they were.
    {
        static const char *const modes[] = {"scaled", "native"};
        cs::Register(cs::Item{"newsec", "width", "Width", "", cs::Type::Int, "10", cs::Effect::Live, false, false, 0, 100,
                              1, nullptr, nullptr, nullptr, 0});
        cs::Register(cs::Item{"newsec", "height", "Height", "", cs::Type::Int, "10", cs::Effect::Live, false, false, 0,
                              100, 1, nullptr, nullptr, nullptr, 0});
        cs::Register(cs::Item{"newsec", "map", "Map", "", cs::Type::Choice, "native", cs::Effect::Live, false, false, 0,
                              0, 0, nullptr, modes, nullptr, 2});
        cs::Register(cs::Item{"other", "intro", "Intro", "", cs::Type::Bool, "on", cs::Effect::Live, false, false, 0, 0,
                              0, nullptr, nullptr, nullptr, 0});
        cs::MoveSection("oldsec", "newsec");
        cs::MoveKey("oldsec", "old_map", "newsec", "map");
        cs::MoveKey("oldsec", "intro", "other", "intro");
        cs::RenameValue("newsec", "map", "original", "native");
        const std::string old = "[oldsec]\r\n"
                                "width = 42\r\n"
                                "height = 7\r\n"
                                "old_map = original\r\n"
                                "intro = off\r\n"
                                "mine = 1\r\n"
                                "\r\n"
                                "[newsec]\r\n"
                                "height = 9\r\n";
        WriteAll(old);
        cs::Load(g_path);
        const std::string got = ReadAll();
        Check(Value("newsec", "width") == "42" && Value("newsec", "height") == "9" && Value("newsec", "map") == "native" &&
                  Value("other", "intro") == "off",
              "moved: old values taken, a new line in the file wins, renamed value");
        Check(got.find("[oldsec]\r\nmine = 1\r\n") != std::string::npos && got.find("width = 42") != std::string::npos &&
                  got.find("map = native") != std::string::npos && got.find("[other]\r\nintro = off") != std::string::npos &&
                  got.find("old_map") == std::string::npos && got.find("height = 7") == std::string::npos &&
                  got.find("height = 9") != std::string::npos,
              "moved: the file has the new lines, the old ones gone, unknown keys kept");
        if (got.find("old_map") != std::string::npos || got.find("width = 42") == std::string::npos) {
            std::printf("  file:\n%s\n", got.c_str());
        }
        const std::wstring bakPath = std::wstring(g_path) + L".bak";
        DeleteFileW(bakPath.c_str());
        cs::Load(g_path);
        Check(ReadAll() == got && GetFileAttributesW(bakPath.c_str()) == INVALID_FILE_ATTRIBUTES &&
                  Value("newsec", "width") == "42",
              "moved: nothing to do the next time");

        // A value renamed only when its line is moved (present = original from an older file -> display): the same
        // value written in the new section itself stays.
        static const char *const looks2[] = {"own", "shown"};
        cs::Register(cs::Item{"newsec", "look2", "Look 2", "", cs::Type::Choice, "shown", cs::Effect::Live, false, false,
                              0, 0, 0, nullptr, looks2, nullptr, 2, nullptr, nullptr, nullptr, nullptr, 1u << 0});
        cs::RenameMovedValue("newsec", "look2", "own", "shown");
        WriteAll("[oldsec]\r\nlook2 = own\r\n");
        cs::Load(g_path);
        Check(Value("newsec", "look2") == "shown" && ReadAll().find("look2 = shown") != std::string::npos,
              "moved only: an older file's value renamed on the move");
        WriteAll("[newsec]\r\nlook2 = own\r\n");
        cs::Load(g_path);
        Check(Value("newsec", "look2") == "own" && ReadAll() == "[newsec]\r\nlook2 = own\r\n" &&
                  !cs::ChoiceListed(cs::Get(cs::Find("newsec", "look2")), 0) &&
                  cs::ChoiceListed(cs::Get(cs::Find("newsec", "look2")), 1),
              "moved only: set in the new section itself, it stays (a value not offered)");
        DeleteFileW(bakPath.c_str());
    }

    // An older file and this version's template: rewritten once with the template's descriptions, the values kept
    // (a renamed one under its new name), a removed setting gone, an unknown line kept; the old file in .bak.
    {
        cs::Retire("test", "gone", nullptr);
        static const char tmpl[] = "; Header of this version.\n"
                                   "\n"
                                   "[test]\n"
                                   "; scaled       = new description (default)\n"
                                   "; scaled_black = another\n"
                                   "look = scaled\n";
        cs::SetTemplate(tmpl);
        const std::wstring bakPath = std::wstring(g_path) + L".bak";
        const std::string old = "; Header of an older version.\r\n"
                                "[test]\r\n"
                                "; framed = old description\r\n"
                                "look = black\r\n"
                                "; a removed setting\r\n"
                                "gone = 1\r\n"
                                "mistyped = 9\r\n";
        WriteAll(old);
        cs::Load(g_path);
        std::string bak;
        if (FILE *f = _wfopen(bakPath.c_str(), L"rb")) {
            char buf[256];
            size_t got;
            while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) bak.append(buf, got);
            std::fclose(f);
        }
        const std::string want = "; Header of this version.\r\n"
                                 "\r\n"
                                 "[test]\r\n"
                                 "; scaled       = new description (default)\r\n"
                                 "; scaled_black = another\r\n"
                                 "look = scaled_black\r\n"
                                 "\r\n"
                                 "; Not described above (kept as written):\r\n"
                                 "mistyped = 9\r\n";
        Check(ReadAll() == want && bak == old && Value("test", "look") == "scaled_black",
              "template: older file rewritten, values kept, old file in .bak");
        DeleteFileW(bakPath.c_str());
        cs::Load(g_path);
        Check(ReadAll() == want && GetFileAttributesW(bakPath.c_str()) == INVALID_FILE_ATTRIBUTES,
              "template: nothing to do the next time");
        WriteAll(old);
        SetFileAttributesW(g_path, FILE_ATTRIBUTE_READONLY);
        cs::Load(g_path);
        Check(ReadAll() == old && Value("test", "look") == "scaled_black",
              "template: read-only file left as it is, values still read");
        SetFileAttributesW(g_path, FILE_ATTRIBUTE_NORMAL);

        // The file deleted by mistake, its .bak still there: made again with the .bak's values; the .bak unchanged.
        DeleteFileW(g_path);
        {
            FILE *f = _wfopen(bakPath.c_str(), L"wb");
            std::fwrite(old.data(), 1, old.size(), f);
            std::fclose(f);
        }
        cs::Request(cs::Find("test", "look"), "scaled", true); // so that the value read can be seen
        cs::RunPending();
        DeleteFileW(g_path);
        cs::Load(g_path);
        std::string bak2;
        if (FILE *f = _wfopen(bakPath.c_str(), L"rb")) {
            char buf[256];
            size_t got;
            while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) bak2.append(buf, got);
            std::fclose(f);
        }
        Check(ReadAll() == want && bak2 == old && Value("test", "look") == "scaled_black",
              "template: no file, .bak there: made from the template with the .bak's values");

        // Saved by an editor as UTF-16: the same settings, in the file as UTF-8 once it is written again.
        {
            const int look = cs::Find("test", "look");
            // As core/save/autosave registers it: with fewer than the player chose, the older autosaves are deleted.
            cs::Register(cs::Item{"gameplay", "autosave_count", "Autosaves", "", cs::Type::Int, "5", cs::Effect::Live, false,
                                  false, 2, 10, 1, nullptr, nullptr, nullptr, 0});
            // (an e with an accent and a letter outside the first 65,536)
            const std::wstring mine = L"; caf\u00e9 \xD83D\xDE00\r\n[test]\r\nlook = scaled_black\r\nmine = 5\r\n"
                                      L"[newsec]\r\nwidth = 77\r\n[gameplay]\r\nautosave_count = 9\r\n";
            const std::string mineUtf8 = "; caf\xC3\xA9 \xF0\x9F\x98\x80\r\n[test]\r\nlook = scaled_black\r\nmine = 5\r\n"
                                         "[newsec]\r\nwidth = 77\r\n[gameplay]\r\nautosave_count = 9\r\n";
            const auto utf16 = [](const std::wstring &text, bool big) {
                std::string out = big ? "\xFE\xFF" : "\xFF\xFE";
                for (const wchar_t c : text) {
                    const char low = static_cast<char>(c & 0xFF), high = static_cast<char>(c >> 8 & 0xFF);
                    out += big ? high : low;
                    out += big ? low : high;
                }
                return out;
            };
            const auto has = [](const std::string &file, const char *line) { return file.find(line) != std::string::npos; };
            const auto allHere = [&](const std::string &file) {
                return has(file, "look = scaled") && has(file, "width = 77") && has(file, "mine = 5") &&
                       has(file, "autosave_count = 9") && file.find('\0') == std::string::npos;
            };
            const auto defaults = [&] {
                cs::SetTemplate(nullptr);
                WriteAll("");
                cs::Load(g_path);
            };
            for (const bool big : {false, true}) {
                const std::string which = big ? "UTF-16, the high byte first: " : "UTF-16: ";
                defaults();
                WriteAll(utf16(mine, big));
                cs::Load(g_path);
                Check(!cs::Unread() && Value("test", "look") == "scaled_black" && Value("newsec", "width") == "77" &&
                          Value("gameplay", "autosave_count") == "9",
                      (which + "read").c_str());
                Check(ReadAll() == utf16(mine, big), (which + "the file not touched by reading it").c_str());
                cs::Request(look, "scaled", true);
                cs::RunPending();
                const std::string file = ReadAll();
                Check(allHere(file) && has(file, "look = scaled\r\n") && has(file, "; caf\xC3\xA9 \xF0\x9F\x98\x80\r\n"),
                      (which + "a change saved: all the others are still in it").c_str());
                cs::Load(g_path);
                Check(Value("test", "look") == "scaled" && Value("newsec", "width") == "77" &&
                          Value("gameplay", "autosave_count") == "9",
                      (which + "... and read again").c_str());

                // This version's template: made again from it at the start, the file as it was in .bak.
                defaults();
                DeleteFileW(bakPath.c_str());
                cs::SetTemplate(tmpl);
                WriteAll(utf16(mine, big));
                cs::Load(g_path);
                Check(allHere(ReadAll()) && has(ReadAll(), "Header of this version") && Read(bakPath) == mineUtf8 &&
                          Value("gameplay", "autosave_count") == "9",
                      (which + "rewritten from the template with its values, the old text in .bak").c_str());

                // The .bak is in UTF-16, and the file missing.
                defaults();
                cs::SetTemplate(tmpl);
                DeleteFileW(g_path);
                {
                    FILE *f = _wfopen(bakPath.c_str(), L"wb");
                    const std::string bytes = utf16(mine, big);
                    std::fwrite(bytes.data(), 1, bytes.size(), f);
                    std::fclose(f);
                }
                cs::Load(g_path);
                Check(allHere(ReadAll()) && Value("test", "look") == "scaled_black" && Value("newsec", "width") == "77",
                      (which + "a .bak in it: its values taken").c_str());
                DeleteFileW(bakPath.c_str());

                // Damaged: half a letter in a line, an odd byte at the end, nothing after its start.
                defaults();
                std::wstring half = mine;
                half.replace(half.find(L'\xDE00'), 1, L"");
                const std::string damaged = utf16(half, big) + "x";
                WriteAll(damaged);
                cs::Load(g_path);
                Check(!cs::Unread() && Value("newsec", "width") == "77" && Value("gameplay", "autosave_count") == "9" &&
                          ReadAll() == damaged,
                      (which + "half a letter and an odd byte: the settings read, the file as it was").c_str());
                cs::Request(look, "scaled", true);
                cs::RunPending();
                Check(has(ReadAll(), "; caf\xC3\xA9 \xEF\xBF\xBD\r\n[test]") && ReadAll().ends_with("autosave_count = 9\r\n"),
                      (which + "... and saved with only that letter lost").c_str());
                for (const size_t size : {size_t{2}, size_t{3}}) {
                    defaults();
                    WriteAll(utf16(L"[", big).substr(0, size));
                    cs::Load(g_path);
                    cs::Request(cs::Find("newsec", "width"), "12", true);
                    cs::RunPending();
                    Check(!cs::Unread() && has(ReadAll(), "[newsec]\r\nwidth = 12\r\n"),
                          (which + "nothing in it: as an empty file").c_str());
                }

                // A long one (this version's own is 22 KB, twice that in UTF-16; the player's own lines come on top).
                defaults();
                std::wstring lines;
                while (lines.size() < 40000) {
                    lines += L"; a line the player wrote\r\n";
                }
                WriteAll(utf16(lines + mine, big));
                cs::Load(g_path);
                Check(Value("newsec", "width") == "77" && Value("gameplay", "autosave_count") == "9",
                      (which + "80,000 bytes: read to the end").c_str());
            }
            // One byte is no mark, and UTF-8 with its own mark is what it was.
            defaults();
            WriteAll("\xFF");
            cs::Load(g_path);
            Check(!cs::Unread() && ReadAll() == "\xFF", "UTF-8: a file of one byte");
            WriteAll("\xEF\xBB\xBF[newsec]\r\nwidth = 78\r\n");
            cs::Load(g_path);
            Check(Value("newsec", "width") == "78", "UTF-8 with a mark: read as before");
            defaults();
            cs::SetTemplate(tmpl);
            FILE *f = _wfopen(bakPath.c_str(), L"wb"); // as it was before this
            std::fwrite(old.data(), 1, old.size(), f);
            std::fclose(f);
        }

        // The file is there but another program has it open: not a missing one. Nothing is written, then or later.
        {
            const std::wstring ini = g_path, tmp = ini + L".tmp";
            const std::string mine = "[test]\r\nlook = scaled_black\r\n[newsec]\r\nwidth = 77\r\n";
            const int look = cs::Find("test", "look");
            char said[160];
            cs::SetNotSaved(&Told);
            WriteAll(mine);
            HANDLE h = Hold(ini, GENERIC_READ | GENERIC_WRITE, 0);
            DWORD start = GetTickCount();
            cs::Load(g_path);
            const DWORD took = GetTickCount() - start;
            Check(h != INVALID_HANDLE_VALUE && cs::Unread() && took >= 900 && took < 5000,
                  "in use: tried for a second, then the defaults");
            Check(Value("test", "look") == "scaled" && Value("newsec", "width") == "10", "in use: every setting at its default");
            CloseHandle(h);
            Check(ReadAll() == mine && Read(bakPath) == old && !There(tmp), "in use: the file and its .bak as they were");
            g_told = 0;
            cs::Request(look, "scaled", true);
            cs::Request(cs::Find("newsec", "width"), "12", true);
            cs::RunPending();
            cs::LastSaveResult(said, sizeof(said));
            Check(ReadAll() == mine && Read(bakPath) == old && Value("newsec", "width") == "12",
                  "in use at start-up: a change later is in effect, but not written");
            Check(g_told == 1 && std::strstr(said, "not saved: ") == said, "in use at start-up: ... and the player is told");
            cs::Load(g_path);
            Check(!cs::Unread() && Value("test", "look") == "scaled_black" && Value("newsec", "width") == "77",
                  "in use: the next start has the settings again");

            // Let go in time: read as always.
            WriteAll(mine);
            h = Hold(ini, GENERIC_READ | GENERIC_WRITE, 0);
            HANDLE t = CreateThread(nullptr, 0, &LetGo, h, 0, nullptr);
            start = GetTickCount();
            cs::Load(g_path);
            Check(GetTickCount() - start >= 250 && !cs::Unread() && Value("test", "look") == "scaled_black" &&
                      Value("newsec", "width") == "77",
                  "in use for a moment: waited for, and read");
            WaitForSingleObject(t, 5000);
            CloseHandle(t);

            // It can be opened, but not read (a part of it is locked).
            WriteAll(mine);
            DeleteFileW(bakPath.c_str());
            h = Hold(ini, GENERIC_READ, FILE_SHARE_READ);
            LockFile(h, 0, 0, 1000, 0);
            cs::Load(g_path);
            CloseHandle(h);
            Check(cs::Unread() && Value("test", "look") == "scaled" && ReadAll() == mine && !There(bakPath),
                  "locked: as in use");

            // In use when a change is saved: not saved (a file with only the changes would replace it), the next time it is.
            cs::Load(g_path);
            const std::string before = ReadAll();
            h = Hold(ini, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_DELETE); // (it could be replaced)
            g_told = 0;
            cs::Request(look, "scaled", true);
            cs::RunPending();
            CloseHandle(h);
            cs::LastSaveResult(said, sizeof(said));
            Check(ReadAll() == before && g_told == 1 && std::strstr(said, "could not save: ") == said,
                  "in use while saving: the file as it was, the player is told");
            cs::Request(look, "scaled", true);
            cs::RunPending();
            Check(Value("newsec", "width") == "77" && ReadAll().find("look = scaled\r\n") != std::string::npos &&
                      ReadAll().find("width = 77") != std::string::npos && g_told == 1,
                  "... and saved the next time, with everything else in it");

            // Somebody only reads it while a change is saved: Windows does not let it be replaced. Tried again for a moment.
            h = Hold(ini, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
            t = CreateThread(nullptr, 0, &LetGoSoon, h, 0, nullptr);
            cs::Request(look, "scaled_black", true);
            cs::RunPending();
            Check(ReadAll().find("look = scaled_black\r\n") != std::string::npos && g_told == 1,
                  "read by another program while saving: waited for, and saved");
            WaitForSingleObject(t, 5000);
            CloseHandle(t);
            h = Hold(ini, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
            const std::string kept = ReadAll();
            cs::Request(look, "scaled", true);
            cs::RunPending();
            CloseHandle(h);
            cs::LastSaveResult(said, sizeof(said));
            Check(ReadAll() == kept && g_told == 2 && std::strstr(said, "could not save ") == said && !There(tmp),
                  "... for too long: not saved, the player is told");

            // In use for a moment while a change is saved: waited for.
            h = Hold(ini, GENERIC_READ | GENERIC_WRITE, 0);
            t = CreateThread(nullptr, 0, &LetGoSoon, h, 0, nullptr);
            cs::Request(look, "scaled", true);
            cs::RunPending();
            Check(ReadAll().find("look = scaled\r\n") != std::string::npos && g_told == 2,
                  "in use for a moment while saving: waited for, and saved");
            WaitForSingleObject(t, 5000);
            CloseHandle(t);

            // Several settings, one save.
            h = Hold(ini, GENERIC_READ | GENERIC_WRITE, 0);
            for (const char *width : {"21", "22", "23"}) {
                cs::Request(cs::Find("newsec", "width"), width, true);
                cs::RunPendingSaveLater();
            }
            Check(g_told == 2 && Value("newsec", "width") == "23", "several settings: in effect at once, saved later");
            cs::SaveWaiting();
            CloseHandle(h);
            Check(g_told == 3, "... with one save: told once");
            cs::Request(cs::Find("newsec", "width"), "31", true);
            cs::RunPendingSaveLater();
            cs::SaveWaiting();
            const std::string saved = ReadAll();
            WriteAll(saved + "; mine\r\n");
            cs::SaveWaiting();
            cs::LastSaveResult(said, sizeof(said));
            Check(saved.find("width = 31") != std::string::npos && ReadAll() == saved + "; mine\r\n" &&
                      std::strstr(said, "saved 1 change") == said,
                  "... and nothing more to save after it");

            // Not allowed to open it (here: a folder has its name): not a missing file either.
            MoveFileW(g_path, (ini + L".aside").c_str());
            CreateDirectoryW(g_path, nullptr);
            cs::Load(g_path);
            Check(cs::Unread() && Value("newsec", "width") == "10", "no access: as in use");
            RemoveDirectoryW(g_path);
            MoveFileW((ini + L".aside").c_str(), g_path);

            // The player's file is still in an earlier folder and could not be copied: no new one is made here.
            DeleteFileW(g_path);
            DeleteFileW(bakPath.c_str());
            cs::Load(g_path, ERROR_SHARING_VIOLATION);
            cs::LastSaveResult(said, sizeof(said));
            Check(cs::Unread() && !There(ini) && std::strstr(said, "not saved: ") == said,
                  "not copied from the earlier folder: nothing is made, the next start copies it");
            WriteAll(mine);
            cs::Load(g_path, ERROR_SHARING_VIOLATION);
            Check(!cs::Unread() && Value("newsec", "width") == "77", "... a file that is here counts");

            // The file is missing and its .bak in use for a moment: waited for.
            DeleteFileW(g_path);
            {
                FILE *f = _wfopen(bakPath.c_str(), L"wb");
                std::fwrite(old.data(), 1, old.size(), f);
                std::fclose(f);
            }
            h = Hold(bakPath, GENERIC_READ | GENERIC_WRITE, 0);
            t = CreateThread(nullptr, 0, &LetGo, h, 0, nullptr);
            cs::Load(g_path);
            Check(!cs::Unread() && There(ini) && Value("test", "look") == "scaled_black",
                  "missing, and its .bak in use for a moment: made from the .bak");
            WaitForSingleObject(t, 5000);
            CloseHandle(t);

            // The file is missing and its .bak in use: no file is made without the .bak's values.
            DeleteFileW(g_path);
            {
                FILE *f = _wfopen(bakPath.c_str(), L"wb");
                std::fwrite(old.data(), 1, old.size(), f);
                std::fclose(f);
            }
            h = Hold(bakPath, GENERIC_READ | GENERIC_WRITE, 0);
            cs::Load(g_path);
            CloseHandle(h);
            Check(cs::Unread() && !There(ini) && Read(bakPath) == old && Value("test", "look") == "scaled",
                  "missing, and its .bak in use: nothing is made");
            cs::Load(g_path);
            Check(!cs::Unread() && There(ini) && Value("test", "look") == "scaled_black",
                  "... and the next start makes it from the .bak");
            cs::SetNotSaved(nullptr);
        }

        // No file and no .bak: the template itself, every setting at its default.
        DeleteFileW(bakPath.c_str());
        DeleteFileW(g_path);
        cs::Load(g_path);
        Check(ReadAll() == tmpl && Value("test", "look") == "scaled" &&
                  GetFileAttributesW(bakPath.c_str()) == INVALID_FILE_ATTRIBUTES,
              "template: no file, no .bak: the template, at the defaults");
        if (ReadAll() != tmpl) std::printf("  file:\n%s\n", ReadAll().c_str());

        // Saving back to the default: a setting the template does not list (newsec.width) loses its
        // line, so the file keeps only what was changed; one the template lists (test.look) is written with the
        // default; a line that already has the default goes at the next save and at Load.
        const int width = cs::Find("newsec", "width");
        cs::Request(width, "20", true);
        cs::RunPending();
        Check(ReadAll().find("width = 20") != std::string::npos, "not in the template: a changed value is written");
        cs::Request(width, "10", true);
        cs::RunPending();
        const std::string afterRemove = ReadAll();
        Check(afterRemove.find("width") == std::string::npos && afterRemove.find("look = scaled\n") != std::string::npos,
              "not in the template: back to the default, the line removed");
        cs::LastSaveResult(result, sizeof(result));
        Check(std::strstr(result, "saved 1 change(s)") != nullptr, "... reported as a change");
        const int look = cs::Find("test", "look");
        cs::Request(look, "scaled_black", true);
        cs::RunPending();
        cs::Request(look, "scaled", true);
        cs::RunPending();
        Check(ReadAll().find("look = scaled\n") != std::string::npos, "in the template: back to the default, written");
        if (ReadAll().find("look = scaled\n") == std::string::npos) std::printf("  file:\n%s\n", ReadAll().c_str());
        WriteAll(ReadAll() + "[newsec]\r\nheight = 10\r\n");
        cs::Request(look, "scaled_black", true);
        cs::RunPending();
        cs::Request(look, "scaled", true);
        cs::RunPending();
        Check(ReadAll().find("height") == std::string::npos && ReadAll().find("look = scaled\n") != std::string::npos,
              "a line that already has the default (not in the template): removed at the next save");
        // At Load: such lines go (the old file in .bak), a changed one and an invalid one stay.
        const std::wstring bakPath2 = std::wstring(g_path) + L".bak";
        DeleteFileW(bakPath2.c_str());
        WriteAll(std::string(tmpl) + "\n[newsec]\nwidth = 10\nheight = 20\nmap = nonsense\n");
        cs::Load(g_path);
        const std::string loaded = ReadAll();
        Check(loaded.find("width") == std::string::npos && loaded.find("height = 20") != std::string::npos &&
                  loaded.find("map = nonsense") != std::string::npos && Value("newsec", "height") == "20" &&
                  GetFileAttributesW(bakPath2.c_str()) != INVALID_FILE_ATTRIBUTES,
              "Load: a line at its default (not in the template) removed, the others kept, the old file in .bak");
        if (loaded.find("width") != std::string::npos) std::printf("  file:\n%s\n", loaded.c_str());
        DeleteFileW(bakPath2.c_str());
        DeleteFileW(g_path);
        cs::SetTemplate(nullptr);
    }

    Translations();
    std::printf("RESULT: %s (%d failure(s))\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
