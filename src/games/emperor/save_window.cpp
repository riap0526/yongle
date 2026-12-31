// Our save window in Yongle: see save_window.h.
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e): the File menu's functions, the dialog's variables and its
// confirm function read from the decompilation; calling conventions checked by disassembly.
#include "games/emperor/save_window.h"

#include "core/diag/guard.h"
#include "core/display/resolution_switch.h"
#include "core/lang/originals.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/options/save_host.h"
#include "core/save/svx_files.h"
#include "core/ui/notice.h"
#include "games/emperor/before_read.h"
#include "games/emperor/game_load.h"
#include "games/emperor/game_menu.h"
#include "games/emperor/notice.h"
#include "games/emperor/options_original.h"
#include "games/emperor/options_text.h"
#include "games/emperor/options_window.h"
#include "games/emperor/save_svx.h"
#include "games/emperor/site.h"

#include <cstring>
#include <string>
#include <utility>

namespace emperor::save_window {
namespace {

namespace co = core::options;
namespace sh = core::options::save_host;
using core::lang::Tr;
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
// The campaign menu as the game opens it from a city: which buttons it has is worked out there. __cdecl, no arguments,
// ret (hooked by games/emperor/save_svx, which has checked its bytes while Reading()).
const Site kOpenCampaignMenu{"campaign_menu_open", 0x516660, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
// "Resume Campaign" on the campaign menu 0x30 (__cdecl, no arguments, ret; ecx and edx not read; called only through
// the menu's button table, 0x853f78): when there is a last saved game (0x10bfece) it reads it (0x516876) and goes to
// the city whatever the read returned.
const Site kResume{"campaign_menu_resume", 0x516850, {0x6a, 0x00, 0xb9, 0xc8, 0x6b, 0x15, 0x01, 0xe8}};

using Void_fn = void(__cdecl *)();
using Method_fn = void(__thiscall *)(void *);
using Text_fn = const char *(__cdecl *)();
using Object_fn = void *(__cdecl *)();
using IsMulti_fn = int(__thiscall *)(void *);
using CityName_fn = const char *(__thiscall *)(void *);

Void_fn o_Load = nullptr, o_Save = nullptr, o_Delete = nullptr, o_Resume = nullptr;

constexpr DWORD kFileName = 0x10ddcd0;  // file_dialog_name (65 bytes)
constexpr DWORD kLastName = 0x10ddc8c;  // current_save_name (68 bytes, up to file_dialog_name)
const Var<char> kMode{0x10c6f88};      // file_dialog_mode: 0 save, 1 load, 2 delete
const Var<int> kButton{0x10c6f60};     // button_param
// The player's city: the one city of empire_cities in use (+4 not 0) whose byte +6 is 0, the city the game itself treats
// as the player's after a load (the game marks it again after each load; a save read after another can be marked as
// another city, and the game's own maps then show that city too). A slot not in use can be all zeros, its +6 as well: an
// empire of 21 cities has one. player_city_index 0x1312498 (0x130f960 + 0x2b38, read by
// player_city_index_get 0x592360) is logged beside it, to compare. Not exactly one marked city: no city's name.
const Var<int> kPlayerCity{0x1312498};
constexpr DWORD kCities = 0xc07b80;
constexpr int kCitySize = 0x3c00, kCityCount = 22, kCityUsedAt = 4, kCityPlayerAt = 6, kCityNameNumber = 7,
              kCityOwnName = 8, kOwnNameSize = 32;
constexpr size_t kNameBuffer = 65;

// The letters the game's text box takes beyond ASCII (text_input_char 0x527d60), in the western code page.
const unsigned char kLetters[] = {0x8c, 0x9c, 0xa1, 0xbf, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9,
                                  0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd8, 0xd9,
                                  0xda, 0xdb, 0xdc, 0xdf, 0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
                                  0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf9,
                                  0xfa, 0xfb, 0xfc, 0};

const Var<unsigned char> kScreen{0x10de045};
const Var<char> kRedraw{0x10de036};
constexpr unsigned char kMainMenu = 0x00, kCampaignMenu = 0x30, kBriefing = 0x35;
const Var<int> kFrames{0x10de418}; // frame_counter: one more at every game_frame

// The game before a read, put back when our reader refused the file: the game goes on to the city as if it had read it.
using Before = emperor::BeforeRead;

std::string g_why; // the reason of a load refused at a menu, for the window opened again ("": none)
void LeaveEmptied(const core::lang::Str &why);
bool g_box = false;               // the game's box with OK is the known one (its bytes, checked by Attach)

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
        const unsigned char *city = At<unsigned char>(kCities + static_cast<DWORD>(i) * kCitySize);
        if (city[kCityUsedAt] != 0 && city[kCityPlayerAt] == 0) {
            marked = i;
            ++count;
        }
    }
    core_log("save window: the player's city: marked (in use, +6 = 0) %d (%d marked); player_city_index %d",
             count == 1 ? marked : -1, count, static_cast<int>(*kPlayerCity));
    if (count != 1) {
        return "";
    }
    // As city_name_get does: the number of a text of group 21, or the city's own name.
    unsigned char *city = At<unsigned char>(kCities + static_cast<DWORD>(marked) * kCitySize);
    if (city[kCityNameNumber] == 0xfe) {
        const char *own = reinterpret_cast<const char *>(city + kCityOwnName);
        return std::string(own, strnlen(own, kOwnNameSize));
    }
    const char *name = core::lang::originals::Text(21, city[kCityNameNumber]);
    if (!name) {
        name = Function<CityName_fn>(kCityName)(city);
    }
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
// the game finished; when it did not (No to saving over a file), it is put back. A load our reader refused is not done
// either, though the game went on as if it was: all as before; in the city the reason is a notice, elsewhere (the
// campaign menu: no notices there) the window opens again with it. When the game had emptied the city already, there is
// no city to go back to: the campaign menu.
bool Confirm(co::SaveMode mode, const char *name)
{
    const Before before;
    const bool load = mode == co::SaveMode::Load;
    g_why.clear();
    if (load) { // as file_menu_load before its dialog
        emperor::save_svx::HoldRefusal();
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
    emperor::save_svx::ChooseFile(""); // the player's choice was for this load, also when the game read nothing
    emperor::save_svx::RefusedSave r;
    const bool refused = load && emperor::save_svx::TakeRefusal(&r);
    if (refused) {
        before.PutBack();
        if (r.emptied && before.screen != kMainMenu && before.screen != kCampaignMenu) {
            LeaveEmptied(*r.why);
        }
        else if (emperor::notice::ShownOn(before.screen)) {
            core::ui::notice::Post(*r.why, true);
        }
        else {
            g_why = Tr(*r.why);
        }
    }
    const bool done = !refused && At<char>(kLastName)[0] != '\0';
    if (!done) {
        std::strncpy(At<char>(kLastName), last.c_str(), kNameBuffer - 1);
    }
    return done;
}

bool Refused(std::string *why)
{
    *why = std::exchange(g_why, std::string());
    return !why->empty();
}

core::diag::Feature g_boxFeature{"the box that says why a save was not read (games/emperor/save_window)"};

// The titles, texts of the game's group 293: the buttons' "Resume Campaign" and "Load Saved Mission".
constexpr int kResumeTitle = 0, kLoadTitle = 1;

struct Reason {
    int title;
    const core::lang::Str *text;
    const core::lang::Str *ourTitle = nullptr; // in place of the game's
};

void TellNow(void *p)
{
    const Reason &r = *static_cast<const Reason *>(p);
    const std::string title = r.ourTitle ? Tr(*r.ourTitle) : emperor::options_original::GameText(293, r.title);
    emperor::game_menu::OkBox(title.c_str(), Tr(*r.text));
}

bool CanTell()
{
    return g_box && core::diag::Enabled(g_boxFeature);
}

// False: an error in the box. It has a screen of its own (0x54), so the caller puts its screen back again.
bool Tell(Reason r)
{
    return core::diag::Guarded(g_boxFeature, &TellNow, &r);
}

// Resume Campaign: a last saved game that is refused leaves the player at the campaign menu, with the reason in the
// game's own box (its title the button's text). Without the box (not the known one, or an error in it before) the game
// goes on as before, to the city, where the notice shows; not to one it has emptied.
void __cdecl Resume_detour()
{
    const bool tell = CanTell();
    const Before before;
    emperor::save_svx::HoldRefusal();
    Original(o_Resume, kResume)();
    emperor::save_svx::RefusedSave r;
    if (!emperor::save_svx::TakeRefusal(&r)) {
        return;
    }
    if (!tell) {
        if (r.emptied) {
            before.PutBack();
        }
        core::ui::notice::Post(*r.why, true);
        return;
    }
    before.PutBack(); // before the box: it puts the screen it found back when it closes
    core_log("save window: Resume Campaign: \"%s\" not read; still at screen 0x%02x", r.path.c_str(), before.screen);
    if (!Tell(Reason{kResumeTitle, r.why})) {
        before.PutBack();
        core_log("save window: Resume Campaign: the reason could not be shown; the player stays at the menu");
    }
}

// The command line's save refused: game_frame has set the city's screen after it. Before the next pass (no tick has
// run yet) the main menu, where a start without one is, and first the reason in the game's box (its title "Load Saved
// Mission"): the main menu runs a loop of its own (0x4fa580) that comes back here only when a button was clicked.
void AfterStart()
{
    const core::lang::Str *why = nullptr;
    if (!emperor::game_load::StartRefused(&why)) {
        return;
    }
    *kScreen = kMainMenu; // before the box: it puts the screen it found back when it closes
    *kRedraw = 1;
    const bool tell = CanTell();
    core_log("save window: the command line's save was not read: the main menu%s",
             tell ? ", after the reason in the game's box" : "");
    if (tell && !Tell(Reason{kLoadTitle, why})) {
        *kScreen = kMainMenu;
        *kRedraw = 1;
        core_log("save window: the reason could not be shown; the player is at the menu");
    }
}

// A mission that did not start, because the city it starts with, of an earlier mission, could not be read: the game goes
// to the campaign menu without a word. The reason in the game's box once the menu has been drawn under it. Without the
// box, or when the player has left the menu already: a notice, which the next city shows (not for a file that is not
// there: the sentence is too long for a notice, and the game says nothing either).
constexpr int kFramesBeforeBox = 3;
constexpr DWORD kModeWaitMs = 2000;

// The screen a box waits on. Its picture is drawn a few frames after the mode has followed it: a box stops the loop that
// changes the mode, and would stand over a picture made for another size. The mode is not waited for without end.
struct Drawn {
    int frame = 0;
    DWORD since = 0;
    void Start()
    {
        frame = *kFrames;
        since = GetTickCount();
    }
    bool Ready()
    {
        if (core::display::resolution::SwitchDue() && GetTickCount() - since < kModeWaitMs) {
            frame = *kFrames;
        }
        return *kFrames - frame >= kFramesBeforeBox;
    }
};

struct {
    const core::lang::Str *text = nullptr; // nullptr: nothing to tell
    const core::lang::Str *notice = nullptr;
    Drawn drawn;
    bool load = false; // not a mission's start: a save read in a city, which is gone
} g_noCity;

// A save the game could not open, after it had emptied the city: as when a mission does not start.
void LeaveEmptied(const core::lang::Str &why)
{
    if (emperor::save_svx::Reading()) {
        Function<Void_fn>(kOpenCampaignMenu)();
    }
    *kScreen = kCampaignMenu;
    *kRedraw = 1;
    g_noCity = {&why, &why, {}, true};
    g_noCity.drawn.Start();
    core_log("save window: the city before the load is gone: the campaign menu");
}

void AfterBriefing()
{
    emperor::save_svx::RefusedSave r;
    if (emperor::save_svx::TakeNoCity(&r)) {
        g_noCity = {!r.why                                      ? &options_text::kMissionMissingCity
                    : r.why == &core::ui::notice::kSaveDamaged ? &options_text::kMissionDamagedCity
                                                               : r.why,
                    r.why, {}, false};
        g_noCity.drawn.Start();
        return;
    }
    if (!g_noCity.text) {
        return;
    }
    const bool tell = *kScreen == kCampaignMenu && CanTell();
    if (tell && !g_noCity.drawn.Ready()) {
        return;
    }
    const auto now = std::exchange(g_noCity, {});
    core_log("save window: %s: %s", now.load ? "a save was not read" : "a mission did not start",
             tell ? "the reason in the game's box" : "no box");
    if (tell && Tell(now.load ? Reason{kLoadTitle, now.text} : Reason{0, now.text, &options_text::kMissionCant})) {
        return;
    }
    if (tell) {
        *kScreen = kCampaignMenu;
        *kRedraw = 1;
        core_log("save window: the reason could not be shown; the player stays at the menu");
    }
    if (now.notice) {
        core::ui::notice::Post(*now.notice, true);
    }
}

// A mission won whose city a later one starts with, and it could not be kept: the game's box over the next mission's
// briefing or the campaign menu, once that is drawn. In a city, or without the box: a notice.
struct {
    bool tell = false, restart = false;
    int screen = -1; // the screen it waits on
    Drawn drawn;
} g_notKept;

void AfterWin()
{
    bool restart = false;
    if (emperor::save_svx::TakeCityNotKept(&restart)) {
        g_notKept = {};
        g_notKept.tell = true;
        g_notKept.restart = restart;
    }
    if (!g_notKept.tell) {
        return;
    }
    const unsigned char screen = *kScreen;
    if (!CanTell() || emperor::notice::ShownOn(screen)) {
        g_notKept = {};
        core_log("save window: the city was not kept for a later mission: a notice");
        core::ui::notice::Post(core::ui::notice::kGameNotSaved, true);
        return;
    }
    if (screen != kBriefing && screen != kCampaignMenu) {
        return;
    }
    if (screen != g_notKept.screen) {
        g_notKept.screen = screen;
        g_notKept.drawn.Start();
    }
    if (!g_notKept.drawn.Ready()) {
        return;
    }
    const core::lang::Str *text = g_notKept.restart ? &options_text::kCityNotKeptRestart : &options_text::kCityNotKept;
    g_notKept = {};
    core_log("save window: the city was not kept for a later mission: the game's box over screen 0x%02x", screen);
    if (!Tell(Reason{0, text, &options_text::kCityNotKeptTitle})) {
        *kScreen = screen;
        *kRedraw = 1;
        core_log("save window: the box could not be shown: a notice");
        core::ui::notice::Post(core::ui::notice::kGameNotSaved, true);
    }
}

bool Frame(core::options::options_host::GameFrame *out)
{
    return emperor::options_window::Frame(out);
}

void __cdecl Load_detour()
{
    sh::OpenOr(co::SaveMode::Load, Original(o_Load, kLoad));
}

void __cdecl Save_detour()
{
    sh::OpenOr(co::SaveMode::Save, Original(o_Save, kSave));
}

void __cdecl Delete_detour()
{
    sh::OpenOr(co::SaveMode::Delete, Original(o_Delete, kDelete));
}


const sh::SaveGame &TheGame()
{
    // Files of our own format only in a run that keeps them from the game; their export only with the game's own question
    // at hand.
    const bool ours = emperor::save_svx::Lists();
    const bool asks = ours && emperor::game_menu::AskSaveOverMatches();
    if (ours && !asks) {
        core_log("save window: the game's question before saving over a file does not match; no export");
    }
    static const sh::ExportGame kExport(&emperor::save_svx::ExportCheck, &emperor::save_svx::ExportBytes,
                                        &emperor::game_menu::AskSaveOver);
    static const sh::SaveGame kGame(emperor::options_window::PauseGame(), &Folder, &CityName, &LastName, &Texts, &Confirm,
                                    co::save_files::ExtraLetters{kLetters, 1252}, co::Font::Disabled, &Frame,
                                    ours ? core::save::svx_files::kSave : nullptr,
                                    ours ? &emperor::save_svx::Classify : nullptr,
                                    ours ? &emperor::save_svx::ChooseFile : nullptr, asks ? &kExport : nullptr,
                                    &emperor::save_svx::StandIns,
                                    ours ? &Refused : nullptr);
    return kGame;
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
    g_box = emperor::game_menu::OkBoxMatches();
    if (g_box && !emperor::game_menu::AttachLines()) {
        core_log("save window: the game's box keeps to one line: only a reason's first sentence is shown");
    }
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
    const bool hooked = Install(kLoad, &Load_detour, o_Load) && Install(kSave, &Save_detour, o_Save) &&
                        Install(kDelete, &Delete_detour, o_Delete);
    if (!sh::AttachWhen(hooked, TheGame())) {
        return false;
    }
    // Only a file of ours is ever refused.
    if (emperor::save_svx::On() && (!Matches(kResume) || !Install(kResume, &Resume_detour, o_Resume))) {
        core_log("save window: Resume Campaign is not hooked; one that cannot be read goes to the city, as in the game");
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

const sh::SaveGame &GameForTest()
{
    return TheGame();
}

bool ConfirmForTest(co::SaveMode mode, const char *name)
{
    return Confirm(mode, name);
}

bool RefusedForTest(std::string *why)
{
    return Refused(why);
}

void SetBoxForTest(bool box)
{
    g_box = box;
}

void ResumeForTest()
{
    Resume_detour();
}

void OnLoop()
{
    AfterStart();
    AfterWin();
    AfterBriefing();
    sh::RunPending();
    emperor::save_svx::LetGo();
}

} // namespace emperor::save_window
