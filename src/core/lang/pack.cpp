// See pack.h.
#include "core/lang/pack.h"

#include "core/hook/site.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/eng_check.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/settings/ini_text.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cctype>
#include <cstdio>
#include <cstring>

namespace core::lang {
namespace {

constexpr const char *kFolder = "languages";
constexpr int kMaxFiles = 8;
constexpr const char *kOurFiles[] = {"common.txt", "game.txt"}; // in the order they are read
constexpr DWORD kLargestOurs = 4 * 1024 * 1024; // bytes; about 100 times what all our texts take

struct State {
    const GameFile *files = nullptr;
    int count = 0;
    std::string base;    // "" in the game
    std::string current; // the folder in use ("" none)
    PackInfo info;       // its pack.ini
    // Per file: 0 not asked yet, 1 the language's file is used, -1 the English one.
    int verdict[kMaxFiles] = {};
    std::string path[kMaxFiles]; // the language's file, as handed to the game
};

State g_state;

bool SameText(const char *a, const char *b)
{
    return _stricmp(a, b) == 0;
}

std::string LowerAscii(std::string s)
{
    for (char &c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool ReadWhole(const std::string &path, std::string *out)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) {
        return false;
    }
    out->clear();
    char buffer[65536];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) {
        out->append(buffer, n);
    }
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

bool Exists(const std::string &path)
{
    const DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string LanguagePath(const std::string &folder, const char *name)
{
    return g_state.base + kFolder + "\\" + folder + "\\" + name;
}

// A folder that can be used: a usable name, a usable pack.ini, at least one of the game's files (in an encoding the
// game can show) or of ours.
bool FolderUsable(const GameFiles &files, const std::string &folder, PackInfo *info)
{
    if (!FolderNameUsable(folder)) {
        core_log("language: languages\\%s: the folder name can only have letters, digits, '-' and '_'; not used",
                 folder.c_str());
        return false;
    }
    std::string ini;
    if (!ReadWhole(g_state.base + kFolder + "\\" + folder + "\\pack.ini", &ini)) {
        core_log("language: languages\\%s: no pack.ini; not used", folder.c_str());
        return false;
    }
    const PackInfo pack = *info = ReadPack(ini, files.game);
    if (!pack.ok) {
        core_log("language: languages\\%s\\pack.ini: %s; not used", folder.c_str(), pack.why.c_str());
        return false;
    }
    if (!pack.gameFilesOk) {
        core_log("language: languages\\%s\\pack.ini: %s; the game's own files there are not used", folder.c_str(),
                 pack.gameFilesWhy.c_str());
    }
    for (int i = 0; pack.gameFilesOk && i < files.count; ++i) {
        if (Exists(LanguagePath(folder, files.files[i].name))) {
            return true;
        }
    }
    for (const char *name : kOurFiles) {
        if (Exists(LanguagePath(folder, name))) {
            return true;
        }
    }
    core_log("language: languages\\%s: no text file that can be used is there; not used", folder.c_str());
    return false;
}

// Our own texts of the folder in use.
void LoadOurs(const unsigned char *letters)
{
    std::vector<StringFile> files;
    for (const char *name : kOurFiles) {
        const std::string path = LanguagePath(g_state.current, name);
        WIN32_FILE_ATTRIBUTE_DATA found;
        if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &found)) {
            core_log("language: languages\\%s: no %s", g_state.current.c_str(), name);
            continue;
        }
        StringFile file{std::string("languages\\") + g_state.current + "\\" + name, {}};
        if (found.nFileSizeHigh != 0 || found.nFileSizeLow > kLargestOurs) {
            core_log("language: %s: too large; not used", file.name.c_str());
        }
        else if (!ReadWhole(path, &file.text)) {
            core_log("language: %s: cannot be read; not used", file.name.c_str());
        }
        else {
            files.push_back(std::move(file));
        }
    }
    if (!files.empty()) {
        UseStrings(files, letters);
    }
}

// value when it is UTF-8, else "".
std::string Utf8Only(const std::string &value)
{
    return cjk::Classify(value) == cjk::Kind::OneByte ? std::string() : value;
}

} // namespace

PackInfo ReadPack(const std::string &ini, const char *game)
{
    std::vector<core::settings::IniLine> lines;
    std::vector<int> invalid;
    core::settings::ReadIni(ini, &lines, &invalid);
    std::string format, encoding, packGame;
    PackInfo info;
    for (const core::settings::IniLine &l : lines) {
        if (SameText(l.section.c_str(), "credits")) {
            if (SameText(l.key.c_str(), "translators")) {
                info.translators = Utf8Only(l.value);
            }
            else if (SameText(l.key.c_str(), "translators_en")) {
                info.translatorsEn = Utf8Only(l.value);
            }
            else if (SameText(l.key.c_str(), "reviewed_by")) {
                info.reviewedBy = Utf8Only(l.value);
            }
            continue;
        }
        if (!SameText(l.section.c_str(), "pack")) {
            continue;
        }
        if (SameText(l.key.c_str(), "format")) {
            format = l.value;
        }
        else if (SameText(l.key.c_str(), "encoding")) {
            encoding = l.value;
        }
        else if (SameText(l.key.c_str(), "game")) {
            packGame = l.value;
        }
        else if (SameText(l.key.c_str(), "name")) {
            info.name = Utf8Only(l.value);
        }
        else if (SameText(l.key.c_str(), "name_en")) {
            info.nameEn = Utf8Only(l.value);
        }
    }
    if (!encoding.empty() && encoding != "1252" && !SameText(encoding.c_str(), "windows-1252")) {
        info.gameFilesOk = false;
        info.gameFilesWhy = "encoding " + encoding + " cannot be shown (only 1252)";
    }
    if (format.empty()) {
        info.why = "no [pack] format";
    }
    else if (format != "1") {
        info.why = "format " + format + " is not known to this version";
    }
    else if (!packGame.empty() && !SameText(packGame.c_str(), game)) {
        info.why = "it is for " + packGame + ", not " + game;
    }
    info.ok = info.why.empty();
    return info;
}

bool FolderNameUsable(const std::string &name)
{
    if (name.empty() || name.size() > 32) {
        return false;
    }
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (!(std::isalnum(u) && u < 0x80) && c != '-' && c != '_') {
            return false;
        }
    }
    return true;
}

int ChooseFolder(const std::vector<std::string> &usable, const std::string &uiLanguage)
{
    if (usable.size() == 1) {
        return 0;
    }
    const std::string ui = LowerAscii(uiLanguage);
    const std::string first = ui.substr(0, ui.find('-'));
    for (const std::string *want : {&ui, &first}) {
        if (want->empty()) {
            continue;
        }
        for (size_t i = 0; i < usable.size(); ++i) {
            if (LowerAscii(usable[i]) == *want) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

void Setup(const GameFiles &files, const std::string &base, const std::string &uiLanguage, const unsigned char *letters)
{
    g_state = State{};
    UseEnglish();
    g_state.files = files.files;
    g_state.count = files.count < kMaxFiles ? files.count : kMaxFiles;
    g_state.base = base;
    std::vector<std::string> folders;
    WIN32_FIND_DATAA found;
    const std::string pattern = base + kFolder + "\\*";
    HANDLE h = FindFirstFileA(pattern.c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) {
        core_log("language: no languages folder; the game's English texts");
        return;
    }
    do {
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && std::strcmp(found.cFileName, ".") != 0 &&
            std::strcmp(found.cFileName, "..") != 0) {
            folders.push_back(found.cFileName);
        }
    } while (FindNextFileA(h, &found));
    FindClose(h);
    std::vector<std::string> usable;
    std::vector<PackInfo> infos;
    for (const std::string &folder : folders) {
        PackInfo info;
        if (FolderUsable(files, folder, &info)) {
            usable.push_back(folder);
            infos.push_back(std::move(info));
        }
    }
    if (usable.empty()) {
        core_log("language: no usable language in the languages folder; the game's English texts");
        return;
    }
    const int chosen = ChooseFolder(usable, uiLanguage);
    if (chosen < 0) {
        core_log("language: %d languages and none is Windows' display language (%s); the game's English texts",
                 static_cast<int>(usable.size()), uiLanguage.c_str());
        return;
    }
    g_state.current = usable[static_cast<size_t>(chosen)];
    g_state.info = infos[static_cast<size_t>(chosen)];
    core_log("language: languages\\%s (of %d usable); each file is checked against the English one when the game "
             "opens it",
             g_state.current.c_str(), static_cast<int>(usable.size()));
    LoadOurs(letters);
}

void SetupForGame(const GameFiles &files)
{
    // The game opens its files by relative names, so the language's files are found the same way: only when the
    // current folder is the exe's.
    char exe[MAX_PATH], cwd[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const DWORD m = GetCurrentDirectoryA(MAX_PATH, cwd);
    char *slash = n > 0 && n < MAX_PATH ? std::strrchr(exe, '\\') : nullptr;
    if (!slash || m == 0 || m >= MAX_PATH) {
        g_state = State{};
        core_log("language: the game's folder is not known; the game's English texts");
        return;
    }
    *slash = 0;
    std::string folder = exe, current = cwd;
    if (!current.empty() && current.back() == '\\') {
        current.pop_back();
    }
    if (_stricmp(folder.c_str(), current.c_str()) != 0) {
        g_state = State{};
        core_log("language: the current folder is not the game's; the game's English texts");
        return;
    }
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = L"";
    char ui[LOCALE_NAME_MAX_LENGTH] = "";
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) > 0) {
        WideCharToMultiByte(CP_ACP, 0, name, -1, ui, sizeof(ui), nullptr, nullptr);
    }
    Setup(files, "", ui, core::site::At<unsigned char>(files.letters));
}

void PretendIfAsked()
{
    constexpr DWORD kChars = 1024; // a test runner may pad its variables with spaces
    wchar_t v[kChars];
    const DWORD n = GetEnvironmentVariableW(kPretendVariable, v, kChars);
    if (n == 0 || n >= kChars) {
        return;
    }
    const int longer = _wtoi(v);
    UsePretended(longer);
    core_log("language: our own texts are shown marked and %d%% longer, to look at the windows (%ls)", longer,
             kPretendVariable);
}

const char *Redirect(const char *name)
{
    if (g_state.current.empty() || !name) {
        return nullptr;
    }
    for (int i = 0; i < g_state.count; ++i) {
        const GameFile &f = g_state.files[i];
        if (!SameText(f.name, name)) {
            continue;
        }
        if (g_state.verdict[i] == 0) {
            const std::string path = LanguagePath(g_state.current, f.name);
            std::string lang, english;
            Verdict v{false, {}};
            if (!g_state.info.gameFilesOk) {
                v.why = g_state.info.gameFilesWhy;
            }
            else if (!Exists(path)) {
                v.why = "not in the language folder";
            }
            else if (!ReadWhole(path, &lang)) {
                v.why = "cannot be read";
            }
            else if (!ReadWhole(g_state.base + f.name, &english)) {
                v.why = "the English file to compare with cannot be read";
            }
            else {
                v = f.kind == FileKind::Text       ? CheckText(lang, english)
                    : f.kind == FileKind::Messages ? CheckMessages(lang, english)
                                                   : CheckKeyed(lang, english);
            }
            g_state.verdict[i] = v.ok ? 1 : -1;
            g_state.path[i] = path;
            if (v.ok) {
                core_log("language: %s from languages\\%s", f.name, g_state.current.c_str());
            }
            else {
                core_log("language: %s: the English file (languages\\%s\\%s: %s)", f.name, g_state.current.c_str(),
                         f.name, v.why.c_str());
            }
        }
        return g_state.verdict[i] > 0 ? g_state.path[i].c_str() : nullptr;
    }
    return nullptr;
}

const std::string &Current()
{
    return g_state.current;
}

} // namespace core::lang
