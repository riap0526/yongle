// See replay.h. Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e, disassembled.
#include "games/emperor/replay.h"

#include "core/diag/autorun.h"
#include "core/diag/guard.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/options/named_text.h"
#include "core/options/replay.h"
#include "core/save/autosave.h"
#include "core/save/mission_start.h"
#include "core/save/replace.h"
#include "core/save/svx_files.h"
#include "core/ui/notice.h"
#include "games/emperor/autosave.h"
#include "games/emperor/before_read.h"
#include "games/emperor/campaign_file.h"
#include "games/emperor/game_menu.h"
#include "games/emperor/open_play.h"
#include "games/emperor/options_text.h"
#include "games/emperor/player_city.h"
#include "games/emperor/save_svx.h"

#include <cstring>
#include <string>

namespace emperor::replay {
namespace {

namespace cf = emperor::campaign_file;
namespace op = emperor::open_play;
namespace ms = core::save::mission_start;
namespace files = core::save::svx_files;
using Answer = core::options::replay::Answer;
using core::site::At;

// Replay map: no arguments, ret. By the kind of game: the map file (0x5d10f0), the campaign menu with Open Play's
// options, or the mission's briefing (0x42e680 with the record in the save), whose button starts the mission.
const Site kReplay{"replay_map", 0x42f500, {0x68, 0xea, 0xe2, 0x0d, 0x01, 0xe8, 0x36, 0x0a}};
// Whether there is something to replay: no arguments, returns al, ret; its one caller (0x591eb0) keeps the answer for the
// lost mission's buttons. For a city from a map file: whether that file is there.
const Site kAvailable{"replay_available", 0x42f3a0, {0xa1, 0x2c, 0xe1, 0x0d, 0x01, 0x81, 0xec, 0x04}};
// The lost mission's button: fades the music out, then jumps to 0x42f500. No arguments; called through its button table
// (0x81d2b4).
const Site kLostButton{"lost_mission_replay", 0x591e70, {0xb9, 0xc8, 0x6b, 0x15, 0x01, 0xe8, 0xc5, 0x10}};
// (1: its mission's goals too): the campaign's file read again into 0x9d09c0, from where the folder flag says;
// __cdecl, 1 argument, ret. The game does the same after each load.
const Site kReload{"campaign_record_reload", 0x43aeb0, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
// (mission from 0): the path of the city kept for it, in the game's buffer, or 0; __thiscall (0x9d09c0), 1 argument,
// ret 4. It only reads the campaign's record.
const Site kCityFile{"campaign_city_file_path", 0x43b500, {0x81, 0xec, 0x04, 0x01, 0x00, 0x00, 0x53, 0x55}};
// The folder of the map files, with the '\' at the end: no arguments, ret (it reads ecx only as a counter).
const Site kMapFolder{"map_folder", 0x431550, {0xa0, 0x45, 0xe0, 0x0d, 0x01, 0x56, 0x3c, 0x3d}};
const Site kSaveDir{"save_dir_path", 0x5a66e0, {0x56, 0x57, 0x8b, 0x3d, 0x48, 0xd5, 0x85, 0x00}};
const Site kMultiState{"multiplayer_state_get", 0x408ac0, {0xb8, 0x48, 0xc3, 0x0b, 0x01, 0xc3, 0x90, 0x90}};
const Site kIsMulti{"is it a multiplayer game", 0x4fae50, {0x8b, 0x51, 0x10, 0x33, 0xc0, 0x85, 0xd2, 0x0f}};
// A sound channel stopped: __thiscall (0x1156bc8), 1 argument, ret 4. The tutorial's place cleared: __thiscall
// (0x1e511b8), no arguments, ret. Both as the campaign menu's Resume (0x516850) calls them around its read.
const Site kStopSound{"sound_channel_stop", 0x762de6, {0x55, 0x8b, 0xec, 0x51, 0x89, 0x4d, 0xfc, 0x8b}};
const Site kTutorialClear{"tutorial_clear", 0x408de0, {0x56, 0x8b, 0xf1, 0x6a, 0xff, 0xe8, 0x16, 0x00}};
constexpr DWORD kSounds = 0x1156bc8, kTutorial = 0x1e511b8;
constexpr DWORD kLoad = 0x534a30; // save_game_load(path, 1): __cdecl, 2 arguments, ret (hooked by games/emperor/game_load)

using Void_fn = void(__cdecl *)();
using Available_fn = bool(__cdecl *)();
using Reload_fn = void(__cdecl *)(int);
using CityFile_fn = const char *(__thiscall *)(void *, int);
using Text_fn = const char *(__cdecl *)();
using Object_fn = void *(__cdecl *)();
using IsMulti_fn = int(__thiscall *)(void *);
using StopSound_fn = void(__thiscall *)(void *, int);
using Method_fn = void(__thiscall *)(void *);
using Load_fn = int(__cdecl *)(const char *, int);

Void_fn o_Replay = nullptr, o_LostButton = nullptr;
Available_fn o_Available = nullptr;

const Var<int> kFromMap{0x10de12c};           // not 0: the city is from a map file
const Var<unsigned char> kGameKind{0x8d379c}; // 1: a campaign, 2: Open Play
constexpr DWORD kMapName = 0x10ddbc0;         // the map file's name, without ".map"
constexpr DWORD kCampaignName = 0x10de2ea;    // the campaign's file, without ".pak"
constexpr std::size_t kNameRoom = 260;
constexpr DWORD kMission = 0xc5cee4;          // the mission's record, as in a save (its title: the campaign's name)
constexpr DWORD kCampaign = 0x9d09c0;         // the campaign's record: of the file read last
constexpr DWORD kRecords = 0x9d0c30;          // ... its ten missions
constexpr DWORD kMaps = 0xa4db84, kOwnMaps = 0xa4e5ac, kFrom = 0xa4e5c0; // ... what CityOf needs
const Var<unsigned char> kInFolder{0xa3806c}; // ... 1: its file is in a folder of its own
const Var<unsigned char> kScreen{0x10de045};
const Var<char> kSidebarDialog{0x115f5a0};
const Var<char> kRedraw{0x10de036};
const Var<int> kEditor{0x88ec38}, kBuildTool{0x88ebdc};

const char kReplayFile[] = "autosave_replay.sav"; // text group 53, 0

core::diag::Feature g_feature{"Replay map of the saved mission (games/emperor/replay)"};
core::diag::Feature g_boxFeature{"the box that says why a mission can't be replayed (games/emperor/replay)"};
bool g_attached = false;

bool On()
{
    // Without the game's box a mission that cannot be replayed would do nothing at all: the game's own way then.
    return g_attached && core::diag::Enabled(g_feature) && core::diag::Enabled(g_boxFeature) && game_menu::Available();
}

std::string Text(DWORD address, std::size_t room = kNameRoom)
{
    const char *s = At<char>(address);
    return std::string(s, strnlen(s, room));
}

std::string Folder()
{
    return core::save::autosave::Join(Function<Text_fn>(kSaveDir)(), "");
}

// ---- the mission of a city

struct Mission {
    std::string campaign; // its file without ".pak"
    int number = 0;       // from 1
    int opening = 0;      // campaign_file kOwnMap, kEarlierCity
};

Mission ReadMission(const unsigned char *record)
{
    const cf::Mission r = cf::ReadMission(record);
    return Mission{r.title, r.number, r.opening};
}

Mission Playing()
{
    return ReadMission(At<unsigned char>(kMission));
}

bool Same(const Mission &a, const Mission &b)
{
    return !a.campaign.empty() && _stricmp(a.campaign.c_str(), b.campaign.c_str()) == 0 && a.number == b.number &&
           a.opening == b.opening;
}

bool Known(const Mission &m)
{
    return !m.campaign.empty() && m.number >= 1 && m.number <= cf::kMissions;
}

std::string KeptName(const Mission &m)
{
    return ms::KeptName(m.campaign, "_" + std::to_string(m.number));
}

bool ReadSave(const std::string &path, ms::File *out)
{
    save_svx::Blocks b;
    if (!save_svx::ReadSave(path, &b)) {
        return false;
    }
    out->bytes = std::move(b.bytes);
    out->mission = std::move(b.mission);
    out->ours = b.ours;
    out->refusal = b.refusal;
    return true;
}

// ---- the check: files and memory only read

enum class Way {
    Game,     // as the game does it
    Campaign, // the same, the campaign's file found and looked at before
    Start,    // the save of the mission's start
    OpenPlay, // Open Play with the city's settings
    None,
};

struct Plan {
    Way way = Way::Game;
    Answer answer = Answer::Yes();
    std::string why; // for the log
    Mission mission;
    ms::Found start;
    cf::Campaign file;
    bool stale = false; // the campaign's record in memory is another campaign's: the kept city is looked for after it is
                        // read again
    op::Settings settings;
    op::Outcome outcome;
};

void Cannot(Plan *p, Answer answer)
{
    p->way = Way::None;
    p->answer = std::move(answer);
}

Answer MissingCampaign(const std::string &name)
{
    return Answer::MissingFile(name + ".pak", core::options::replay::FolderName(cf::kBase));
}

Answer Damaged(const std::string &name)
{
    return Answer::Other(core::options::NamedText(core::options::menu_text::kCampaignDamaged, name));
}

void FromMapFile(Plan *p)
{
    p->why = "a city from a map file";
    if (!Original(o_Available, kAvailable)()) {
        const char *folder = Function<Text_fn>(kMapFolder)();
        Cannot(p, Answer::MissingFile(Text(kMapName, 64) + ".map",
                                      core::options::replay::FolderName(folder ? folder : "")));
    }
}

void OpenPlay(Plan *p)
{
    p->settings = op::Now();
    p->outcome = op::NowOutcome();
    std::string why;
    if (!op::Known(p->settings, &why)) {
        p->why = "Open Play, its settings are not as known: " + why;
        return;
    }
    const std::string era = op::EraName(p->settings.era), &map = p->settings.map;
    const cf::Campaign file = cf::Read(cf::kBase, era, *kInFolder == 1);
    if (file.state == cf::State::Missing) {
        Cannot(p, MissingCampaign(era));
        return;
    }
    if (file.state == cf::State::Damaged) {
        core_log("replay: \"%s\": %s", file.path.c_str(), file.why.c_str());
        Cannot(p, Damaged(era));
        return;
    }
    if (!map.empty()) {
        const std::string path = "Cities\\" + map + ".map";
        if (!core::save::replace::Exists(path)) {
            Cannot(p, Answer::MissingFile(map + ".map", "Cities"));
            return;
        }
        if (!cf::Unpacks(path, &why)) { // the game would take another map without a word
            p->why = "Open Play, \"" + path + "\" cannot be read: " + why;
            return;
        }
    }
    p->way = Way::OpenPlay;
}

// The city kept for mission k (from 0), as the record in memory names it: nothing said when it is there and is the city
// of the mission before k.
void KeptCity(Plan *p, int k)
{
    const char *path = Function<CityFile_fn>(kCityFile)(At<void>(kCampaign), k);
    save_svx::Blocks b;
    if (!path || !path[0] || !save_svx::ReadKeptCity(path, &b)) {
        core_log("replay: no city kept for this mission: \"%s\"", path ? path : "");
        Cannot(p, Answer::MissingCity(options_text::kReplayMissingCity));
        return;
    }
    if (b.otherVersion) {
        core_log("replay: \"%s\" is of an older version of the game: left to the game", path);
        return;
    }
    if (b.mission.empty()) {
        Cannot(p, Answer::Other(*b.refusal));
        return;
    }
    const auto cityOf = [](int n) {
        return cf::CityOf(At<unsigned char>(kOwnMaps), At<const char[260]>(kMaps), At<unsigned char>(kFrom), n);
    };
    int before = k - 1;
    while (before >= 0 && cityOf(before) != cityOf(k)) {
        --before;
    }
    const Mission kept = ReadMission(b.mission.data());
    if (_stricmp(kept.campaign.c_str(), p->mission.campaign.c_str()) != 0 || kept.number != before + 1) {
        core_log("replay: \"%s\" is the city of \"%s\", mission %d, not of mission %d, which this one goes on from", path,
                 kept.campaign.c_str(), kept.number, before + 1);
        Cannot(p, Answer::MissingCity(options_text::kReplayMissingCity));
        return;
    }
    if (b.refusal) {
        Cannot(p, Answer::Other(*b.refusal));
    }
}

void Decide(Plan *p)
{
    if (Function<IsMulti_fn>(kIsMulti)(Function<Object_fn>(kMultiState)()) != 0) {
        p->why = "a multiplayer game";
        return;
    }
    // In the game's own order (0x42f543; the tutorials' part before it never runs, 0x40ff40 always says no).
    if (*kFromMap != 0) {
        FromMapFile(p);
        return;
    }
    if (*kGameKind == 2) {
        OpenPlay(p);
        return;
    }
    if (*kGameKind != 1) {
        p->why = "not a campaign's mission";
        return;
    }
    p->mission = Playing();
    if (!Known(p->mission)) {
        p->why = "the mission's record is not as known";
        return;
    }
    if (p->mission.opening != cf::kOwnMap) { // what the game takes for one that goes on from a city
        const Mission playing = p->mission;
        p->start = ms::Find(ms::Wanted(
            Folder(), kReplayFile, KeptName(playing),
            [&playing](const std::vector<unsigned char> &record) { return Same(playing, ReadMission(record.data())); },
            &ReadSave));
        if (p->start.found) {
            p->way = Way::Start;
            return;
        }
    }
    const std::string name = Text(kCampaignName);
    const int k = p->mission.number - 1;
    p->file = cf::Read(cf::kBase, name, *kInFolder == 1);
    if (p->file.state != cf::State::Ok) {
        core_log("replay: \"%s\": %s", p->file.path.c_str(),
                 p->file.state == cf::State::Missing ? "not there" : p->file.why.c_str());
    }
    if (p->file.state == cf::State::Missing) {
        Cannot(p, MissingCampaign(name));
        return;
    }
    if (p->file.state == cf::State::Unknown) {
        p->why = "the campaign's file is not laid out as known";
        return;
    }
    // The start of the mission goes by the file, not by the save. A damaged one has no last mission: -1.
    const cf::Mission &m = p->file.missions[k];
    if (k > p->file.last || (m.opening == cf::kOwnMap && !m.map)) {
        Cannot(p, Damaged(name));
        return;
    }
    p->way = Way::Campaign;
    p->why = m.opening == cf::kOwnMap ? "from the campaign's file" : "from the city of the mission before it";
    p->stale = !cf::SameMissions(p->file, At<unsigned char>(kRecords));
    if (m.opening != cf::kOwnMap && !p->stale) {
        KeptCity(p, k);
    }
}

// Nothing to replay from, but there is a start that cannot be read: that is what the player can do something about.
void StartFirst(Plan *p)
{
    if (p->way == Way::None && p->start.refusal) {
        Cannot(p, Answer::Other(*p->start.refusal));
    }
}

void DecideBody(void *p)
{
    Decide(static_cast<Plan *>(p));
    StartFirst(static_cast<Plan *>(p));
}

// ---- what the player sees

struct Say {
    const core::options::NamedText &text;
};

void SayNow(void *p)
{
    game_menu::ShowMessage(core::lang::Tr(options_text::kReplayCant), static_cast<Say *>(p)->text);
}

// An automatic run has nobody to close the box: only the log, unless it asks for the box (to take its picture).
bool BoxAllowed()
{
    char v[8] = "";
    return !core::diag::autorun::Requested() ||
           (GetEnvironmentVariableA("IMPRESSIONS_REPLAY_BOX", v, sizeof(v)) != 0 && std::strcmp(v, "show") == 0);
}

void Tell(const core::options::NamedText &text)
{
    core_log("replay: not possible: %s", text.ForLog().c_str());
    if (!BoxAllowed()) {
        return;
    }
    Say say{text};
    core::diag::Restore undo;
    undo.Save(kScreen.ptr()); // the box runs on a screen of its own
    if (!core::diag::Guarded(g_boxFeature, &SayNow, &say, &undo)) {
        *kRedraw = 1;
    }
}

// ---- the replays

struct Prepare {
    Plan *plan;
    core::diag::Restore *undo;
};

// The game reads the campaign's file from where the last campaign's was: that is made right first, and the record in
// memory too when it is another campaign's (its file was not there when the save was read).
void PrepareBody(void *p)
{
    Prepare &a = *static_cast<Prepare *>(p);
    Plan &plan = *a.plan;
    const unsigned char inFolder = plan.file.inFolder ? 1 : 0;
    if (*kInFolder != inFolder) {
        a.undo->Set(kInFolder.ptr(), inFolder);
    }
    if (!plan.stale) {
        return;
    }
    Function<Reload_fn>(kReload)(0);
    core_log("replay: the record in memory was another campaign's; read again from \"%s\"", plan.file.path.c_str());
    const int k = plan.mission.number - 1;
    if (plan.file.missions[k].opening != cf::kOwnMap) {
        KeptCity(&plan, k);
        StartFirst(&plan);
    }
}

// False: it is not possible after all, and the player was told.
bool Prepared(Plan &p)
{
    core::diag::Restore undo;
    Prepare a{&p, &undo};
    if (!core::diag::Guarded(g_feature, &PrepareBody, &a, &undo)) {
        core_log("replay: an error while the campaign was looked up again: nothing replayed");
        return false;
    }
    if (p.way == Way::None) {
        Tell(p.answer.Text());
        return false;
    }
    return true;
}

void FromCampaign(Plan &p)
{
    if (!Prepared(p)) {
        return;
    }
    core_log("replay: \"%s\", mission %d: %s", p.mission.campaign.c_str(), p.mission.number, p.why.c_str());
    Original(o_Replay, kReplay)();
}

struct Keep {
    const Mission &mission;
    const ms::File &file;
};

// A start found elsewhere is kept from now on too.
void KeepFoundBody(void *p)
{
    const Keep &a = *static_cast<Keep *>(p);
    const std::string folder = Folder();
    std::string why;
    if (!core::save::replace::Exists(folder + KeptName(a.mission)) &&
        !ms::Keep(folder, KeptName(a.mission), a.file, &why)) {
        core_log("replay: the start is not kept: %s", why.c_str());
    }
}

// The save of the start, read as the campaign menu's Resume reads the last save. One that is refused before the game
// begins to read leaves the player where they were.
void FromStart(const Plan &p)
{
    if (!p.start.kept) {
        Keep a{p.mission, p.start.file};
        core::diag::Guarded(g_feature, &KeepFoundBody, &a);
    }
    core_log("replay: \"%s\", mission %d: from its start \"%s\"", p.mission.campaign.c_str(), p.mission.number,
             p.start.path.c_str());
    const BeforeRead before;
    *kBuildTool = 0;
    Function<StopSound_fn>(kStopSound)(At<void>(kSounds), 0);
    *kEditor = 0;
    save_svx::HoldRefusal();
    save_svx::ChooseFile(p.start.path); // this one of the two of its name
    player_city::OurLoad(true);
    const int r = reinterpret_cast<Load_fn>(kLoad + g_imageShift)(p.start.path.c_str(), 1);
    player_city::OurLoad(false);
    save_svx::ChooseFile("");
    save_svx::RefusedSave refused;
    const bool wasRefused = save_svx::TakeRefusal(&refused);
    if (wasRefused ? refused.emptied : r != 0) {
        // Another program took the file after it was checked. The game had emptied the city before it opened it.
        *kScreen = 0x30; // the campaign menu
        *kRedraw = 1;
        core_log("replay: the game did not read \"%s\": the campaign menu", p.start.path.c_str());
        Tell(core::ui::notice::kSaveInUse);
        return;
    }
    if (wasRefused) {
        before.PutBack();
        core_log("replay: \"%s\" not read; still at screen 0x%02x", refused.path.c_str(), before.screen);
        Tell(*refused.why);
        return;
    }
    Function<Method_fn>(kTutorialClear)(At<void>(kTutorial));
    *kScreen = 1;
    *kSidebarDialog = 0;
    *kRedraw = 1;
    const Mission now = Playing();
    core_log("replay: the city now: \"%s\", mission %d%s", now.campaign.c_str(), now.number,
             Same(p.mission, now) ? "" : ": NOT the mission asked for");
}

void ReopenBody(void *p)
{
    const Plan &a = *static_cast<const Plan *>(p);
    op::Reopen(a.settings, a.outcome);
}

void FromOpenPlay(Plan &p)
{
    if (core::diag::Guarded(g_feature, &ReopenBody, &p)) {
        return;
    }
    op::AfterError();
    *kScreen = 0x30; // the campaign menu, where every start begins: what there is of a city is not to be played
    *kRedraw = 1;
    core_log("replay: an error while Open Play was started again: the campaign menu");
}

void __cdecl Replay_detour()
{
    Plan p;
    if (!On() || !core::diag::Guarded(g_feature, &DecideBody, &p)) {
        Original(o_Replay, kReplay)();
        return;
    }
    switch (p.way) {
    case Way::Game:
        core_log("replay: the game's own (%s)", p.why.c_str());
        Original(o_Replay, kReplay)();
        break;
    case Way::Campaign: FromCampaign(p); break;
    case Way::Start: FromStart(p); break;
    case Way::OpenPlay: FromOpenPlay(p); break;
    case Way::None: Tell(p.answer.Text()); break;
    }
}

bool __cdecl Available_detour()
{
    return On() || Original(o_Available, kAvailable)();
}

void __cdecl LostButton_detour()
{
    Plan p;
    if (On() && core::diag::Guarded(g_feature, &DecideBody, &p)) {
        if (p.way == Way::None) {
            Tell(p.answer.Text());
            return;
        }
        if (p.way == Way::Campaign && !Prepared(p)) { // before the music fades
            return;
        }
    }
    Original(o_LostButton, kLostButton)();
}

// Replay map, before its question.
Answer Check()
{
    Plan p;
    if (!On() || !core::diag::Guarded(g_feature, &DecideBody, &p)) {
        return Answer::Yes();
    }
    return p.answer;
}

// ---- the start kept

void KeepBody(void *)
{
    const Mission m = Playing();
    if (*kFromMap != 0 || !Known(m) || m.opening == cf::kOwnMap) {
        return; // a map of its own is always in the campaign's file
    }
    const std::string folder = Folder();
    const std::string path = files::Pick(folder + kReplayFile, "", files::Pair(".sav", files::kSave));
    ms::File file;
    std::string why = "it is not there";
    bool ok = ReadSave(path, &file);
    if (ok && (file.refusal || file.mission.empty() || !Same(m, ReadMission(file.mission.data())))) {
        ok = false;
        why = file.refusal ? file.refusal->english : "it is another mission's (it was not written now)";
    }
    ok = ok && ms::Keep(folder, KeptName(m), file, &why);
    core_log("replay: the start of \"%s\", mission %d %s%s", m.campaign.c_str(), m.number, ok ? "kept as " : "NOT kept: ",
             ok ? KeptName(m).c_str() : why.c_str());
}

void MissionSaved()
{
    if (On()) {
        core::diag::Guarded(g_feature, &KeepBody, nullptr);
    }
}

} // namespace

void Attach()
{
    if (!game_menu::Available()) {
        core_log("replay: the game menu (its box) is not available: Replay map as the game has it");
        return;
    }
    // 0x42f500's first bytes were checked by the game menu too, before this hook.
    const Site *sites[] = {&kReplay,  &kAvailable, &kLostButton, &kReload,    &kCityFile,     &kMapFolder,
                           &kSaveDir, &kMultiState, &kIsMulti,   &kStopSound, &kTutorialClear};
    bool match = op::SitesMatch();
    for (const Site *s : sites) {
        if (!Matches(*s)) {
            core_log("replay: %s at 0x%lx does not match", s->name, static_cast<unsigned long>(s->address));
            match = false;
        }
    }
    if (!match) {
        core::diag::Disable(g_feature, "a function of the game does not match");
        return;
    }
    // One that fails leaves the feature off: the hooks before it only call the game's functions.
    if (!op::Attach() || !Install(kReplay, &Replay_detour, o_Replay) ||
        !Install(kAvailable, &Available_detour, o_Available) || !Install(kLostButton, &LostButton_detour, o_LostButton)) {
        core::diag::Disable(g_feature, "a hook could not be installed");
        return;
    }
    AttachForTest();
    core_log("replay: Replay map starts the mission of the city again, or says what is missing");
}

void AttachForTest()
{
    g_attached = true;
    game_menu::SetReplayCheck(&Check);
    emperor::autosave::OnMissionSaved(&MissionSaved);
}

void MissionSavedForTest()
{
    MissionSaved();
}

const Detour *Detours(int *count)
{
    static const Detour kDetours[] = {
        {&kReplay, reinterpret_cast<void *>(&Replay_detour)},
        {&kAvailable, reinterpret_cast<void *>(&Available_detour)},
        {&kLostButton, reinterpret_cast<void *>(&LostButton_detour)},
    };
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

} // namespace emperor::replay
