// Our save window in Yongle: see save_window.h.
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e): the File menu's functions, the dialog's variables and its
// confirm function read from the decompilation; calling conventions checked by disassembly.
#include "games/emperor/save_window.h"

#include "core/log.h"
#include "core/options/save_host.h"
#include "games/emperor/options_original.h"
#include "games/emperor/options_window.h"
#include "games/emperor/site.h"

#include <cstring>
#include <string>

namespace emperor::save_window {
namespace {

namespace co = core::options;
namespace sh = core::options::save_host;
using core::site::At;

// The File menu's Load / Save / Delete game (__cdecl, no arguments): each lists the saves folder, sets game_screen
// 0x0d (the file dialog) and its mode. Hooked: our window opens instead.
const Site kLoad{"file_menu_load", 0x4014a0, {0x81, 0xec, 0x04, 0x01, 0x00, 0x00, 0x55, 0x56}};
const Site kSave{"file_menu_save", 0x401660, {0x81, 0xec, 0x04, 0x01, 0x00, 0x00, 0x53, 0x56}};
const Site kDelete{"file_menu_delete", 0x4017a0, {0x81, 0xec, 0x04, 0x01, 0x00, 0x00, 0x53, 0x56}};
// file_dialog_confirm (__cdecl, no arguments, ret): the dialog's OK with button_param 1: builds the path in a 100-byte
// buffer from the folder below, file_dialog_name and ".sav", then by file_dialog_mode reads (after checking that the
// file is there), or saves (asking first with the game's own box when the file is there; No returns at once), and
// back to the city; only these finished paths copy the name into current_save_name.
const Site kConfirm{"file_dialog_confirm", 0x4018e0, {0x55, 0x8b, 0xec, 0x6a, 0xff, 0x68, 0x40, 0x25}};
// The saves folder as the confirm function builds it: 0x4010c0 (multiplayer) unless the game is single player
// (0x4fae50 on 0x408ac0's object is false), then 0x5a66e0 ("save\<player>\"). Both __cdecl, no arguments, returning
// a string (the "reads ecx" of a linear walk is their strlen's "or ecx, -1"); 0x408ac0 __cdecl returning the object;
// 0x4fae50 __thiscall on it, returning [this + 0x10] != 0.
const Site kSaveDir{"save_dir_path", 0x5a66e0, {0x56, 0x57, 0x8b, 0x3d, 0x48, 0xd5, 0x85, 0x00}};
const Site kMultiDir{"save_dir_multiplayer", 0x4010c0, {0x56, 0x57, 0x8b, 0x3d, 0x48, 0xd5, 0x85, 0x00}};
const Site kMultiState{"multiplayer_state_get", 0x408ac0, {0xb8, 0x48, 0xc3, 0x0b, 0x01, 0xc3, 0x90, 0x90}};
const Site kIsMulti{"messages_third_button", 0x4fae50, {0x8b, 0x51, 0x10, 0x33, 0xc0, 0x85, 0xd2, 0x0f}};
// city_name_get (ecx = a city of empire_cities 0xc07b80, 22 of 0x3c00 bytes; no stack arguments, ret): its name.
const Site kCityName{"city_name_get", 0x4451c0, {0x8a, 0x41, 0x07, 0x3c, 0xfe, 0x75, 0x04, 0x8d}};
// What file_menu_load does before its dialog, besides the dialog itself (the confirm function stops the game's
// sounds 0x416f00 / 0x416f20 again itself): 0x5004f0 on multiplayer_state_get's object (__thiscall, no stack
// arguments, ret: resets that object's state) and the building tool let go. Done before a load is handed over.
const Site kLoadReset{"load_reset_session", 0x5004f0, {0x56, 0x8b, 0xf1, 0x6a, 0x00, 0xe8, 0x26, 0xbd}};
const Var<int> kBuildTool{0x88ebdc}; // build_tool (0: none)

using Void_fn = void(__cdecl *)();
using Method_fn = void(__thiscall *)(void *);
using Text_fn = const char *(__cdecl *)();
using Object_fn = void *(__cdecl *)();
using IsMulti_fn = int(__thiscall *)(void *);
using CityName_fn = const char *(__thiscall *)(void *);

Void_fn o_Load = nullptr, o_Save = nullptr, o_Delete = nullptr;

constexpr DWORD kFileName = 0x10ddcd0;  // file_dialog_name (65 bytes)
constexpr DWORD kLastName = 0x10ddc8c;  // current_save_name (68 bytes, up to file_dialog_name)
const Var<char> kMode{0x10c6f88};      // file_dialog_mode: 0 save, 1 load, 2 delete
const Var<int> kButton{0x10c6f60};     // button_param
// The player's city: the one city of empire_cities whose byte +6 is 0, the city the game itself treats as the player's
// after a load (the game marks it again after each load; a save read after another can be marked as another city, and
// the game's own maps then show that city too). player_city_index 0x1312498 (0x130f960 + 0x2b38, read by
// player_city_index_get 0x592360) is logged beside it, to compare. Not exactly one marked city: no city's name.
const Var<int> kPlayerCity{0x1312498};
constexpr DWORD kCities = 0xc07b80;
constexpr int kCitySize = 0x3c00, kCityCount = 22, kCityPlayerAt = 6;
constexpr size_t kNameBuffer = 65;

// The letters the game's text box takes beyond ASCII (text_input_char 0x527d60), in the western code page.
const unsigned char kLetters[] = {0x8c, 0x9c, 0xa1, 0xbf, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9,
                                  0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd8, 0xd9,
                                  0xda, 0xdb, 0xdc, 0xdf, 0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
                                  0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf9,
                                  0xfa, 0xfb, 0xfc, 0};

std::string Folder()
{
    const bool multi = Function<IsMulti_fn>(kIsMulti)(Function<Object_fn>(kMultiState)()) != 0;
    const char *dir = Function<Text_fn>(multi ? kMultiDir : kSaveDir)();
    return dir ? dir : "";
}

std::string CityName()
{
    int marked = -1, count = 0;
    for (int i = 0; i < kCityCount; ++i) {
        if (At<unsigned char>(kCities + static_cast<DWORD>(i) * kCitySize)[kCityPlayerAt] == 0) {
            marked = i;
            ++count;
        }
    }
    core_log("save window: the player's city: marked (+6 = 0) %d (%d marked); player_city_index %d",
             count == 1 ? marked : -1, count, static_cast<int>(*kPlayerCity));
    if (count != 1) {
        return "";
    }
    const char *name =
        Function<CityName_fn>(kCityName)(At<unsigned char>(kCities + static_cast<DWORD>(marked) * kCitySize));
    return name ? name : "";
}

std::string LastName()
{
    return std::string(At<char>(kLastName), strnlen(At<char>(kLastName), kNameBuffer));
}

// The game's own titles: text group 43 by mode (0 save, 1 load; 6 delete) and 2 "File does not exist.".
void Texts(co::SaveTexts *t)
{
    t->title[0] = emperor::options_original::GameText(43, 0);
    t->title[1] = emperor::options_original::GameText(43, 1);
    t->title[2] = emperor::options_original::GameText(43, 6);
    t->missing = emperor::options_original::GameText(43, 2);
}

// The name to the game's dialog code, as its OK would (see kConfirm). current_save_name, emptied first, says whether
// the game finished; when it did not (No to saving over a file), it is put back.
bool Confirm(co::SaveMode mode, const char *name)
{
    if (mode == co::SaveMode::Load) { // as file_menu_load before its dialog
        Function<Method_fn>(kLoadReset)(Function<Object_fn>(kMultiState)());
        *kBuildTool = 0;
    }
    const std::string last = LastName();
    std::memset(At<char>(kFileName), 0, kNameBuffer);
    std::strncpy(At<char>(kFileName), name, kNameBuffer - 1);
    *kMode = static_cast<char>(mode);
    *kButton = 1;
    At<char>(kLastName)[0] = '\0';
    Function<Void_fn>(kConfirm)();
    const bool done = At<char>(kLastName)[0] != '\0';
    if (!done) {
        std::strncpy(At<char>(kLastName), last.c_str(), kNameBuffer - 1);
    }
    return done;
}

bool Frame(core::options::options_host::GameFrame *out)
{
    return emperor::options_window::Frame(out);
}

void __cdecl Load_detour()
{
    if (!sh::Open(co::SaveMode::Load)) {
        Original(o_Load, kLoad)();
    }
}

void __cdecl Save_detour()
{
    if (!sh::Open(co::SaveMode::Save)) {
        Original(o_Save, kSave)();
    }
}

void __cdecl Delete_detour()
{
    if (!sh::Open(co::SaveMode::Delete)) {
        Original(o_Delete, kDelete)();
    }
}


int g_fileMenu = -1; // FileMenuMatches: -1 not checked yet (checked before the hooks change the first bytes)

} // namespace

bool FileMenuMatches()
{
    if (g_fileMenu < 0) {
        g_fileMenu = Matches(kLoad) && Matches(kSave) && Matches(kDelete) ? 1 : 0;
    }
    return g_fileMenu == 1;
}

bool Attach()
{
    FileMenuMatches(); // checked once, before our hooks change their first bytes
    const Site *sites[] = {&kLoad, &kSave, &kDelete, &kConfirm, &kSaveDir, &kMultiDir, &kMultiState, &kIsMulti, &kCityName,
                           &kLoadReset};
    for (const Site *s : sites) {
        if (!Matches(*s)) {
            core_log("save window: %s at 0x%lx does not match; the game's own file dialog stays", s->name, s->address);
            return false;
        }
    }
    if (!emperor::options_window::HasPainter()) {
        core_log("save window: the options window is not available; the game's own file dialog stays");
        return false;
    }
    static const sh::SaveGame kGame(emperor::options_window::PauseGame(), &Folder, &CityName, &LastName, &Texts, &Confirm,
                                    co::save_files::ExtraLetters{kLetters, 1252}, co::Font::Disabled, &Frame, nullptr,
                                    nullptr, nullptr, nullptr);
    sh::Attach(kGame);
    if (!Install(kLoad, &Load_detour, o_Load) || !Install(kSave, &Save_detour, o_Save) ||
        !Install(kDelete, &Delete_detour, o_Delete)) {
        core_log("save window: the File menu's functions could not be hooked; the game's own file dialog stays");
        return false;
    }
    return true;
}

void MenuLoad()
{
    Function<Void_fn>(kLoad)();
}

void MenuSave()
{
    Function<Void_fn>(kSave)();
}

void MenuDelete()
{
    Function<Void_fn>(kDelete)();
}

bool ConfirmForTest(co::SaveMode mode, const char *name)
{
    return Confirm(mode, name);
}

void OnLoop()
{
    sh::RunPending();
}

} // namespace emperor::save_window
