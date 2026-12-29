// See pack.h.
#include "core/lang/pack.h"

#include "core/hook/site.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/eng_check.h"
#include "core/lang/font_text.h"
#include "core/lang/game_texts.h"
#include "core/lang/name_text.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/settings/ini_text.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <utility>

namespace core::lang {
namespace {

constexpr const char *kFolder = "languages";
constexpr int kMaxFiles = 8;
constexpr const char *kOurFiles[] = {"common.txt", "game.txt"}; // in the order they are read
constexpr DWORD kLargestOurs = 4 * 1024 * 1024; // bytes; about 100 times what all our texts take
// The game's texts in lines (core/lang/game_texts.h), by FileKind.
constexpr const char *kLineFiles[] = {"text.txt", "mm.txt", "eventmsg.txt"};
constexpr DWORD kLargestLines = 16 * 1024 * 1024; // about 30 times what the largest one takes
// Whole files of the game. A file that does not fit into memory would end the program before anything is in the log.
constexpr DWORD kLargestWhole = kLargestLines;

} // namespace

struct Prepared {
    const GameFile *files = nullptr;
    int count = 0;
    const text_room::Rooms *rooms = nullptr;
    std::string base;   // "" in the game
    std::string folder; // "": English
    PackInfo info;      // its pack.ini
    const Table *ours = nullptr;
    const cjk::FontSet *fonts = nullptr;
    // Per file: 0 not asked yet, 1 the language's file is used, -1 the English one.
    mutable int verdict[kMaxFiles] = {};
    mutable int missing[kMaxFiles] = {};     // sentences it has not (event messages)
    mutable std::string path[kMaxFiles]; // the language's file, as handed to the game
    mutable int left[kMaxFiles] = {};    // texts that stayed in English when it was made from lines
    // By FileKind: the lines, once they were asked for (nullptr: none).
    mutable const game_texts::Lines *lines[3] = {};
    mutable bool linesRead[3] = {};
};

namespace {

const Prepared g_english;
const Prepared *g_state = &g_english;
const unsigned char *g_letters = nullptr;
const unsigned char *g_shown = nullptr; // UseLetters
std::string g_base; // the last Prepare's; empty: the current folder, from which the game opens its files too
bool g_fontsNamed = false;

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

// false: not there, cannot be read, or larger than most (then *tooLarge).
bool ReadWhole(const std::string &path, DWORD most, std::string *out, bool *tooLarge = nullptr)
{
    // Windows' own functions: the folders are looked at while our DLL is being loaded (core/lang/setting.h).
    const HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    out->clear();
    std::vector<char> buffer(65536);
    DWORD n = 0;
    bool ok;
    while ((ok = ReadFile(f, buffer.data(), static_cast<DWORD>(buffer.size()), &n, nullptr) != 0) && n > 0) {
        if (n > most - out->size()) {
            ok = false;
            if (tooLarge) {
                *tooLarge = true;
            }
            break;
        }
        out->append(buffer.data(), n);
    }
    CloseHandle(f);
    return ok;
}

bool Exists(const std::string &path)
{
    const DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string LanguagePath(const std::string &base, const std::string &folder, const char *name)
{
    return base + kFolder + "\\" + folder + "\\" + name;
}

// A folder that can be used: a usable name, a usable pack.ini, at least one of the game's files (in an encoding the
// game can show) or of ours. log: why not.
bool FolderUsable(const GameFiles &files, const std::string &base, const std::string &folder, PackInfo *info, bool log)
{
    const auto no = [log, &folder](const std::string &why) {
        if (log) {
            core_log("language: languages\\%s%s; not used", folder.c_str(), why.c_str());
        }
        return false;
    };
    if (!FolderNameUsable(folder)) {
        return no(": the folder name can only have letters, digits, '-' and '_'");
    }
    if (SameText(folder.c_str(), kAuto) || SameText(folder.c_str(), kEnglish)) {
        return no(": this name has a meaning of its own in the settings");
    }
    std::string ini;
    bool tooLarge = false;
    if (!ReadWhole(LanguagePath(base, folder, "pack.ini"), kLargestPack, &ini, &tooLarge)) {
        return no(tooLarge ? "\\pack.ini: too large" : ": no pack.ini");
    }
    *info = ReadPack(ini, files.game);
    if (info->utf8 && !files.utf8) {
        info->gameFilesOk = false;
        info->gameFilesWhy = "texts of the game's own cannot be shown in a language's fonts yet";
    }
    const PackInfo pack = *info;
    if (!pack.ok) {
        return no("\\pack.ini: " + pack.why);
    }
    if (!pack.gameFilesOk && log) {
        core_log("language: languages\\%s\\pack.ini: %s; whole files of the game's there are not used (files in lines are)", folder.c_str(),
                 pack.gameFilesWhy.c_str());
    }
    for (int i = 0; pack.gameFilesOk && i < files.count; ++i) {
        if (Exists(LanguagePath(base, folder, files.files[i].name))) {
            return true;
        }
    }
    for (const char *name : kOurFiles) {
        if (Exists(LanguagePath(base, folder, name))) {
            return true;
        }
    }
    for (const char *name : kLineFiles) {
        if (game_texts::Supported() && Exists(LanguagePath(base, folder, name))) {
            return true;
        }
    }
    return no(": no text file that can be used is there");
}

// Our own texts of a folder (nullptr: it has none).
const Table *ReadOurs(const std::string &base, const std::string &folder, const unsigned char *letters, bool ownFont)
{
    std::vector<StringFile> files;
    for (const char *name : kOurFiles) {
        const std::string path = LanguagePath(base, folder, name);
        WIN32_FILE_ATTRIBUTE_DATA found;
        if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &found)) {
            core_log("language: languages\\%s: no %s", folder.c_str(), name);
            continue;
        }
        StringFile file{std::string("languages\\") + folder + "\\" + name, {}};
        if (found.nFileSizeHigh != 0 || found.nFileSizeLow > kLargestOurs) {
            core_log("language: %s: too large; not used", file.name.c_str());
        }
        else if (!ReadWhole(path, kLargestOurs, &file.text)) {
            core_log("language: %s: cannot be read; not used", file.name.c_str());
        }
        else {
            files.push_back(std::move(file));
        }
    }
    return files.empty() ? nullptr : ReadStrings(files, letters, ownFont);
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
        if (SameText(l.section.c_str(), "fonts")) {
            const std::pair<const char *, std::string *> keys[] = {{"small", &info.fonts.side},
                                                                   {"normal", &info.fonts.normal},
                                                                   {"text", &info.fonts.text},
                                                                   {"large", &info.fonts.title}};
            for (const auto &[key, file] : keys) {
                if (SameText(l.key.c_str(), key)) {
                    *file = l.value;
                    info.hasFonts = info.hasFonts || !l.value.empty();
                }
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
        else if (SameText(l.key.c_str(), "made_for")) {
            info.madeFor = Utf8Only(l.value);
        }
    }
    const bool utf8 = SameText(encoding.c_str(), "utf-8") || SameText(encoding.c_str(), "utf8");
    if (info.hasFonts && (utf8 || encoding.empty())) {
        info.utf8 = true;
    }
    else if (!encoding.empty() && encoding != "1252" && !SameText(encoding.c_str(), "windows-1252")) {
        info.gameFilesOk = false;
        info.gameFilesWhy = "encoding " + encoding + " cannot be shown (" +
                            (utf8 ? "utf-8 needs [fonts])" : info.hasFonts ? "only utf-8 or 1252)" : "only 1252)");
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

namespace {

enum class Chinese { None, Traditional, Simplified };

// Which Chinese a code in lower case stands for: by its script ("zh-hant-hk"), else by the place.
Chinese ChineseOf(const std::string &code)
{
    const auto starts = [&code](const std::string &with) { return code == with || code.starts_with(with + "-"); };
    for (const char *one : {"zh-hant", "zh-tw", "zh-hk", "zh-mo"}) {
        if (starts(one)) {
            return Chinese::Traditional;
        }
    }
    for (const char *one : {"zh-hans", "zh-cn", "zh-sg"}) {
        if (starts(one)) {
            return Chinese::Simplified;
        }
    }
    return Chinese::None;
}

} // namespace

int ChooseFolder(const std::vector<std::string> &usable, const std::string &uiLanguage)
{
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
    // No folder has that name. Chinese is written in two ways, in more places than there are packs: one for the same way.
    const Chinese chinese = ChineseOf(ui);
    if (chinese == Chinese::None) {
        return -1;
    }
    const std::string usual = chinese == Chinese::Traditional ? "zh-tw" : "zh-cn";
    int same = -1;
    for (size_t i = 0; i < usable.size(); ++i) {
        const std::string folder = LowerAscii(usable[i]);
        if (folder == usual) {
            return static_cast<int>(i);
        }
        if (same < 0 && ChineseOf(folder) == chinese) {
            same = static_cast<int>(i);
        }
    }
    return same;
}

std::vector<Language> Languages(const GameFiles &files, const std::string &base, bool log)
{
    std::vector<Language> usable;
    WIN32_FIND_DATAA found;
    HANDLE h = FindFirstFileA((base + kFolder + "\\*").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) {
        if (log) {
            core_log("language: no languages folder; the game's English texts");
        }
        return usable;
    }
    std::vector<std::string> folders;
    do {
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && std::strcmp(found.cFileName, ".") != 0 &&
            std::strcmp(found.cFileName, "..") != 0) {
            folders.push_back(found.cFileName);
        }
    } while (FindNextFileA(h, &found));
    FindClose(h);
    std::sort(folders.begin(), folders.end(),
              [](const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    for (const std::string &folder : folders) {
        PackInfo info;
        if (!FolderUsable(files, base, folder, &info, log)) {
            continue;
        }
        if (usable.size() >= kMostLanguages) {
            if (log) {
                core_log("language: languages\\%s and the ones after it: more than %d; not used", folder.c_str(),
                         static_cast<int>(kMostLanguages));
            }
            break;
        }
        usable.push_back(Language{folder, std::move(info)});
    }
    if (usable.empty() && log) {
        core_log("language: no usable language in the languages folder; the game's English texts");
    }
    return usable;
}

namespace {

// A file of lines as a whole; false: not there, or not usable (logged).
bool ReadLinesFile(const std::string &path, const std::string &name, std::string *text)
{
    WIN32_FILE_ATTRIBUTE_DATA found;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &found)) {
        return false;
    }
    if (found.nFileSizeHigh != 0 || found.nFileSizeLow > kLargestLines || !ReadWhole(path, kLargestLines, text)) {
        core_log("language: %s: too large, or cannot be read; not used", name.c_str());
        return false;
    }
    return true;
}

// The language's lines for the files of a kind, or nullptr.
const game_texts::Lines *LinesOf(const Prepared &p, FileKind kind)
{
    const size_t k = static_cast<size_t>(kind);
    if (!p.linesRead[k] && !p.folder.empty() && game_texts::Supported()) {
        p.linesRead[k] = true;
        const std::string path = LanguagePath(p.base, p.folder, kLineFiles[k]);
        const std::string name = std::string(kFolder) + "\\" + p.folder + "\\" + kLineFiles[k];
        std::string text;
        if (!ReadLinesFile(path, name, &text)) {
            return nullptr;
        }
        game_texts::Lines *lines = new game_texts::Lines(game_texts::ReadLines(name, text, true));
        if (lines->entries.empty()) {
            core_log("language: %s: no texts in it", name.c_str());
            delete lines;
            return nullptr;
        }
        p.lines[k] = lines;
    }
    return p.lines[k];
}

// The language's file of the game's file number i, or nullptr: judged once, logged.
const char *FileOf(const Prepared &p, int i)
{
    const GameFile &f = p.files[i];
    if (p.verdict[i] == 0) {
        const std::string path = LanguagePath(p.base, p.folder, f.name);
        std::string lang, english;
        bool tooLarge = false;
        Verdict v{false, {}, {}};
        if (!p.info.gameFilesOk) {
            v.why = p.info.gameFilesWhy;
        }
        else if (!Exists(path)) {
            v.why = "not in the language folder";
        }
        else if (!ReadWhole(path, kLargestWhole, &lang, &tooLarge)) {
            v.why = tooLarge ? "too large" : "cannot be read";
        }
        else if (!ReadWhole(p.base + f.name, kLargestWhole, &english)) {
            v.why = "the English file to compare with cannot be read";
        }
        else {
            v = f.kind == FileKind::Text       ? CheckText(lang, english)
                : f.kind == FileKind::Messages ? CheckMessages(lang, english)
                                               : CheckKeyed(lang, english);
            if (v.ok && f.kind == FileKind::Text) {
                v = CheckCodes(lang, english);
            }
            if (v.ok && f.kind == FileKind::Text && p.rooms) {
                v = CheckRoom(lang, english, *p.rooms, p.rooms->editorFile && SameText(f.name, p.rooms->editorFile));
            }
            if (v.ok && f.kind == FileKind::Messages && p.rooms) {
                v = CheckTitles(lang, english, *p.rooms);
            }
            if (v.ok && p.info.utf8) {
                v = CheckUtf8(lang, f.kind == FileKind::Text ? kTextStrings : f.kind == FileKind::Messages ? kMessageStrings : 0,
                              std::move(v));
            }
        }
        p.verdict[i] = v.ok ? 1 : -1;
        p.missing[i] = static_cast<int>(v.missing.size());
        p.path[i] = path;
        if (v.ok) {
            core_log("language: %s from languages\\%s", f.name, p.folder.c_str());
        }
        else if (Exists(path) || !LinesOf(p, f.kind)) {
            core_log("language: %s: the English file (languages\\%s\\%s: %s)", f.name, p.folder.c_str(), f.name,
                     v.why.c_str());
        }
        if (!v.missing.empty()) {
            core_log("language: %s: %d sentences are not in it (the first: %.60s); the English ones are used", f.name,
                     static_cast<int>(v.missing.size()), v.missing[0].c_str());
        }
    }
    return p.verdict[i] > 0 ? p.path[i].c_str() : nullptr;
}

} // namespace

namespace {

// The folders with fonts, for the names of files (core/lang/name_text.h): Windows' display language first.
void GiveFolders(const std::vector<Language> &usable, const std::string &base, const std::string &ui)
{
    std::vector<std::string> names;
    std::vector<name_text::Folder> folders;
    for (const Language &l : usable) {
        if (l.info.hasFonts) {
            names.push_back(l.folder);
            folders.push_back(name_text::Folder{LanguagePath(base, l.folder, ""), l.info.fonts});
        }
    }
    if (const int first = ChooseFolder(names, ui); first > 0) {
        std::rotate(folders.begin(), folders.begin() + first, folders.begin() + first + 1);
    }
    name_text::SetFolders(std::move(folders), g_letters);
}

} // namespace

const Prepared *Prepare(const GameFiles &files, const std::string &base, const std::string &want, const std::string &ui,
                        const unsigned char *letters, bool check)
{
    letters = g_shown ? g_shown : letters;
    g_letters = letters;
    g_base = base;
    std::vector<Language> usable = Languages(files, base, true);
    g_fontsNamed = std::any_of(usable.begin(), usable.end(), [](const Language &l) { return l.info.hasFonts; });
    GiveFolders(usable, base, ui);
    if (usable.empty()) {
        return SameText(want.c_str(), kAuto) || SameText(want.c_str(), kEnglish) ? &g_english : nullptr;
    }
    if (SameText(want.c_str(), kEnglish)) {
        core_log("language: English is chosen (%d languages usable); the game's English texts",
                 static_cast<int>(usable.size()));
        return &g_english;
    }
    int chosen = -1;
    if (SameText(want.c_str(), kAuto)) {
        std::vector<std::string> names;
        for (const Language &l : usable) {
            names.push_back(l.folder);
        }
        chosen = ChooseFolder(names, ui);
        if (chosen < 0) {
            core_log("language: %d usable and none is Windows' display language (%s); the game's English texts",
                     static_cast<int>(usable.size()), ui.c_str());
            return &g_english;
        }
    }
    else {
        for (size_t i = 0; i < usable.size(); ++i) {
            if (SameText(usable[i].folder.c_str(), want.c_str())) {
                chosen = static_cast<int>(i);
            }
        }
        if (chosen < 0) {
            core_log("language: languages\\%s: not there, or not usable", want.c_str());
            return nullptr;
        }
    }
    Prepared *p = new Prepared;
    p->files = files.files;
    p->count = files.count < kMaxFiles ? files.count : kMaxFiles;
    p->rooms = files.rooms;
    p->base = base;
    p->folder = usable[static_cast<size_t>(chosen)].folder;
    p->info = std::move(usable[static_cast<size_t>(chosen)].info);
    core_log("language: languages\\%s (of %d usable); each file is checked against the English one%s", p->folder.c_str(),
             static_cast<int>(usable.size()), check ? "" : " when the game opens it");
    if (p->info.hasFonts) {
        const char *why = font_text::WhyNot();
        if (why) {
            core_log("language: languages\\%s: its fonts cannot be used: %s", p->folder.c_str(), why);
        }
        else {
            p->fonts = cjk::LoadFonts(LanguagePath(base, p->folder, ""), p->info.fonts);
        }
        if (!p->fonts) {
            core_log("language: languages\\%s: not used without its fonts", p->folder.c_str());
            delete p;
            return nullptr;
        }
    }
    p->ours = ReadOurs(base, p->folder, letters, p->fonts != nullptr);
    if (check) {
        bool any = Count(p->ours) > 0;
        for (int i = 0; i < p->count; ++i) {
            any = FileOf(*p, i) != nullptr || LinesOf(*p, p->files[i].kind) != nullptr || any;
        }
        if (!any) {
            core_log("language: languages\\%s: nothing of it can be used", p->folder.c_str());
            return nullptr;
        }
    }
    return p;
}

const Prepared *Use(const Prepared *language)
{
    const Prepared *before = g_state;
    g_state = language ? language : &g_english;
    g_folder.store(!g_state->folder.empty(), std::memory_order_release);
    font_text::Use(g_state->fonts);
    UseTable(g_state->ours);
    return before;
}

const std::string &Folder(const Prepared *language)
{
    return language ? language->folder : g_english.folder;
}

void Setup(const GameFiles &files, const std::string &base, const std::string &want, const std::string &ui,
           const unsigned char *letters)
{
    const Prepared *p = Prepare(files, base, want, ui, letters, false);
    Use(p ? p : Prepare(files, base, kAuto, ui, letters, false));
}

bool GameBase(std::string *base, const char **why)
{
    // The game opens its files by relative names, so the language's files are found the same way: only when the
    // current folder is the exe's.
    base->clear();
    char exe[MAX_PATH], cwd[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const DWORD m = GetCurrentDirectoryA(MAX_PATH, cwd);
    char *slash = n > 0 && n < MAX_PATH ? std::strrchr(exe, '\\') : nullptr;
    if (!slash || m == 0 || m >= MAX_PATH) {
        *why = "the game's folder is not known";
        return false;
    }
    *slash = 0;
    std::string current = cwd;
    if (!current.empty() && current.back() == '\\') {
        current.pop_back();
    }
    *why = "the current folder is not the game's";
    return SameText(exe, current.c_str());
}

std::string WindowsLanguage()
{
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = L"";
    char ui[LOCALE_NAME_MAX_LENGTH] = "";
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) > 0) {
        WideCharToMultiByte(CP_ACP, 0, name, -1, ui, sizeof(ui), nullptr, nullptr);
    }
    return ui;
}

int SetupForGame(const GameFiles &files, const std::string &want)
{
    std::string base;
    const char *why = nullptr;
    if (!GameBase(&base, &why)) {
        Use(nullptr);
        core_log("language: %s; the game's English texts", why);
        return 0;
    }
    Setup(files, base, want, WindowsLanguage(), core::site::At<unsigned char>(files.letters));
    return static_cast<int>(Languages(files, base, false).size());
}

bool PretendIfAsked()
{
    constexpr DWORD kChars = 1024; // a test runner may pad its variables with spaces
    wchar_t v[kChars];
    const DWORD n = GetEnvironmentVariableW(kPretendVariable, v, kChars);
    if (n == 0 || n >= kChars) {
        return false;
    }
    const int longer = _wtoi(v);
    UsePretended(longer);
    core_log("language: our own texts are shown marked and %d%% longer, to look at the windows (%ls)", longer,
             kPretendVariable);
    return true;
}

const char *Redirect(const char *name, bool *gaps)
{
    if (gaps) {
        *gaps = false;
    }
    if (g_state->folder.empty() || !name) {
        return nullptr;
    }
    for (int i = 0; i < g_state->count; ++i) {
        if (SameText(g_state->files[i].name, name)) {
            const char *file = FileOf(*g_state, i);
            if (gaps) {
                *gaps = file && g_state->missing[i] > 0;
            }
            return file;
        }
    }
    return nullptr;
}

game_texts::Letters CurrentLetters()
{
    return {g_state->fonts != nullptr, g_letters};
}

bool ReadOfLanguage(const std::string &file, std::string *text, std::string *name)
{
    if (g_state->folder.empty()) {
        return false;
    }
    *name = std::string(kFolder) + "\\" + g_state->folder + "\\" + file;
    return ReadLinesFile(LanguagePath(g_state->base, g_state->folder, file.c_str()), *name, text);
}

const char *LinesFile(FileKind kind)
{
    return game_texts::Supported() ? kLineFiles[static_cast<size_t>(kind)] : nullptr;
}

FileLines GivenLines(const char *name)
{
    FileLines given{nullptr, {}, CurrentLetters()};
    for (int i = 0; name && i < g_state->count; ++i) {
        const GameFile &f = g_state->files[i];
        if (SameText(f.name, name) && !FileOf(*g_state, i)) {
            given.lines = LinesOf(*g_state, f.kind);
            if (given.lines && f.kind != FileKind::Keyed && !ReadWhole(g_state->base + f.name, kLargestWhole, &given.english)) {
                core_log("language: %s: the English texts (the file could not be read)", name);
                g_state->left[i] = 1;
                given.lines = nullptr;
            }
        }
    }
    return given;
}

bool EnglishFile(const char *name, std::string *english)
{
    return name && *name && ReadWhole(g_base + name, kLargestWhole, english);
}

void NoteLeft(const char *name, int left)
{
    for (int i = 0; i < g_state->count; ++i) {
        if (SameText(g_state->files[i].name, name)) {
            g_state->left[i] = left;
        }
    }
}

const std::string &Current()
{
    return g_state->folder;
}

void UseLetters(const unsigned char *letters)
{
    g_shown = letters;
}

bool FontsNamed()
{
    return g_fontsNamed;
}

bool FontsLost()
{
    return g_state->fonts && !font_text::Works();
}

void FontsFailed()
{
    if (g_state->fonts) {
        core_log("language: languages\\%s: not used without its fonts; the English texts", g_state->folder.c_str());
        Use(nullptr);
    }
}

void LoadFontsForNames(const std::vector<Language> &languages)
{
    static bool tried = false;
    if (tried || g_state->fonts || font_text::WhyNot()) {
        return;
    }
    for (const Language &l : languages) {
        if (!l.info.hasFonts) {
            continue;
        }
        tried = true;
        if (const cjk::FontSet *fonts = cjk::LoadFonts(LanguagePath(g_base, l.folder, ""), l.info.fonts)) {
            core_log("language: the fonts of languages\\%s show the languages' names", l.folder.c_str());
            font_text::Spare(fonts);
            return;
        }
    }
}

bool ShowableNow(std::string *text)
{
    char32_t missing = 0;
    return Showable(text, g_letters, &missing) || font_text::CanShow(*text);
}

bool SomeEnglish()
{
    bool some = false;
    for (int i = 0; i < g_state->count; ++i) {
        const bool file = FileOf(*g_state, i) != nullptr;
        some = (file ? g_state->missing[i] > 0 : !LinesOf(*g_state, g_state->files[i].kind) || g_state->left[i] > 0) || some;
    }
    return some;
}

} // namespace core::lang
