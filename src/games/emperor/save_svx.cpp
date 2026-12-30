// Every save written as ".svx" and read back: see save_svx.h.
#include "games/emperor/save_svx.h"

#include "core/diag/guard.h"
#include "core/hook/limit_table.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/zlib_inflate.h"
#include "core/save/autosave.h"
#include "core/save/file_names.h"
#include "core/save/replace.h"
#include "core/save/svx.h"
#include "core/save/svx_files.h"
#include "core/ui/notice.h"
#include "games/emperor/campaign_file.h"
#include "games/emperor/game_load.h"
#include "games/emperor/larger_tables.h"
#include "games/emperor/save_preview.h"
#include "games/emperor/save_walk.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <utility>
#include <vector>

namespace emperor::save_svx {
namespace {

namespace svx = core::save::svx;
namespace rp = core::save::replace;
namespace files = core::save::svx_files;
namespace notice = core::ui::notice;
using core::lang::Tr;
namespace sh = core::options::save_host;
namespace lt = emperor::larger_tables;
using core::save::file_names::IsStandIn;
using core::save::file_names::Unclear;
using core::site::At;
using core::site::LimitTable;

constexpr const auto &kMark = save_preview::kSvxMark;
const files::Pair kSaveNames{".sav", files::kSave};
const files::Pair kLinkedNames{".dat", files::kLinkedCity};

// save_game_save(path), __cdecl, ret; two callers push a second argument it does not read. 0: written. 1: the file
// could not be opened, after the game's own message (0x53497d).
const Site kSaveGame{"save_game_save", 0x534880, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
// game_serialize(archive, header only), __cdecl, ret: the whole city stored or read (0x40cf90: [archive + 0x14] bit 0
// clear when storing). With the second argument's low byte not 0 only the head is read (0x5305e8).
const Site kSerialize{"game_serialize", 0x52fda0, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
// AfxThrowFileException(cause, the Windows error, the file's name), __stdcall, ret 0xc. Called from CFile's Write
// (0x77c33b: fewer bytes written than asked) and through 0x77caa3 from Write, Flush and Close; each caller goes on to
// an ordinary return when it returns.
const Site kThrowFile{"AfxThrowFileException", 0x77cb64, {0xb8, 0x10, 0x86, 0x7a, 0x00, 0xe8, 0x9a, 0xdf}};
// The game's file class: open(path, mode, exception), __thiscall, ret 0xc, 0 when it cannot.
const Site kFileOpen{"game_file_open", 0x447c90, {0x8b, 0x44, 0x24, 0x0c, 0x55, 0x8b, 0x6c, 0x24}};
// The start of a mission (0x42e6a0, __cdecl, no arguments, ret; al 0 when the last mission's city is not there): it
// opens that city's file at 0x42e7cd, reads it with game_serialize at 0x42e827 and closes it at 0x42e842.
const Site kMissionBegin{"the start of a mission", 0x42e6a0, {0x6a, 0xff, 0x64, 0xa1, 0x00, 0x00, 0x00, 0x00}};
const Site kLinkedOpenCall{"the start of a mission: the last city's file", 0x42e7cd,
                           {0xe8, 0xbe, 0x94, 0x01, 0x00, 0x85, 0xc0, 0x75}};
// file_dialog_confirm 0x4018e0: call file_exists (reading and deleting); call fopen(path, "r") (saving over a file).
const Site kExistsCall{"file_dialog_confirm: is the file there", 0x401a58,
                       {0xe8, 0x43, 0x89, 0x12, 0x00, 0x83, 0xc4, 0x04}};
const Site kOverCall{"file_dialog_confirm: is there one to save over", 0x401b09,
                     {0xe8, 0x0f, 0x31, 0x36, 0x00, 0x83, 0xc4, 0x08}};
// fopen(path, "rb") only to see whether it is there: the lost mission's replay save, and the last saved game at the
// campaign menu.
const Site kReplayCall{"a lost mission: is the replay save there", 0x42f456,
                       {0xe8, 0xc2, 0x57, 0x33, 0x00, 0x83, 0xc4, 0x10}};
const Site kResumeCall{"the campaign menu: is the last saved game there", 0x5166a3,
                       {0xe8, 0x75, 0xe5, 0x24, 0x00, 0x83, 0xc4, 0x08}};
// cmdline_parse 0x474f10, of "/sg=<file>" (at most 259 characters, into cmdline_file 0xc056a4): call file_exists; add
// esp, 4, then of its extension and ".sav" (0x82ab64) call _stricmp 0x766520; add esp, 8. A file either call turns down
// is left out without a word.
const Site kStartExistsCall{"cmdline_parse: is the save there", 0x474fbb,
                            {0xe8, 0xe0, 0x53, 0x0b, 0x00, 0x83, 0xc4, 0x04}};
const Site kStartExtensionCall{"cmdline_parse: is it a save", 0x474fd8,
                               {0xe8, 0x43, 0x15, 0x2f, 0x00, 0x83, 0xc4, 0x08}};
const Site kFileExists{"file_exists", 0x52a3a0, {0x56, 0x8b, 0x74, 0x24, 0x08, 0x57, 0x68, 0x00}};
const Site kFopen{"fopen", 0x764c1d, {0x6a, 0x40, 0xff, 0x74, 0x24, 0x0c, 0xff, 0x74}};
// The campaign menu (__cdecl, no arguments, ret): [0x10bfecd] is 1 when the player's folder has any "*.sav" (its
// "Load Saved Mission" button); nothing in the function reads it.
const Site kCampaignMenu{"campaign_menu_open", 0x516660, {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x6a, 0xff}};
const Var<char> kAnySaves{0x10bfecd};
// Deleting a player: after the loop that deletes each "*.sav" of the folder, call [RemoveDirectoryA] (6 bytes).
const Site kRemoveFolderCall{"deleting a player: the folder", 0x5a6d9a,
                             {0xff, 0x15, 0x78, 0x91, 0x7a, 0x00, 0x8d, 0x4c}};
const Site kSaveDir{"save_dir_path", 0x5a66e0, {0x56, 0x57, 0x8b, 0x3d, 0x48, 0xd5, 0x85, 0x00}};
// multiplayer_state_get, __cdecl, the object; 0x4fae50 __thiscall on it: not 0 in a multiplayer game (the game's own
// question when it writes the save's multiplayer flag, 0x52fa62, and before an autosave, 0x5357b6).
const Site kMultiState{"multiplayer_state_get", 0x408ac0, {0xb8, 0x48, 0xc3, 0x0b, 0x01, 0xc3, 0x90, 0x90}};
const Site kIsMulti{"is it a multiplayer game", 0x4fae50, {0x8b, 0x51, 0x10, 0x33, 0xc0, 0x85, 0xd2, 0x0f}};
// city_warning_show(id, a value, a value), __cdecl, ret: 7 is "Game saved" (save_game_save shows it at 0x5349dd). It
// shows nothing while the Warnings switch is 0.
const Site kWarningShow{"city_warning_show", 0x547e60, {0xa0, 0x31, 0xe1, 0x0d, 0x01, 0x81, 0xec, 0xf4}};
const Var<char> kWarnings{0x10de131};
constexpr int kGameSaved = 7;
// While storing, the game frees the memory of 232 records (0xc5db78, 0x144 bytes each: +4 and +0x138 cleared, 0x4825f0)
// and makes it again after writing them (0x482600, __thiscall on the record, no arguments, ret). It makes only a record
// whose +4 is 0; on any other it resets the record.
const Site kRecordMake{"a record's memory made again", 0x482600, {0x8b, 0x41, 0x04, 0x85, 0xc0, 0x75, 0x2b, 0x8b}};
constexpr DWORD kRecords = 0xc5db78, kRecordSize = 0x144;
constexpr int kRecordCount = 232;
// The return addresses of save_game_save's callers that matter: the player's save (0x401b74) and the city kept for the
// next mission (0x55e959). The others write a fixed name (the autosaves, 0x53589f).
constexpr DWORD kPlayerSave = 0x401b79, kLinkedSave = 0x55e95e;
// Where the start of a mission returns to when its briefing (screen 0x35) was left by the button: on al 0 the game goes
// to the campaign menu (0x42f300) without a word. Open Play starts one too (0x586be8) and throws on al 0.
constexpr DWORD kBriefingBegin = 0x42f2fc;

// The campaign's record (0x9d09c0), as the game reads it for the name of a mission's city file (0x43b500): ten missions
// of 0x164 bytes (+0xc its number from 1, +0x54 is 3 in the last one); ten map names of 260 bytes; ten bytes, 1: the
// mission has a map of its own; ten bytes, the mission whose city another one goes on with (both from 0).
constexpr int kMissions = 10;
struct MissionRecord {
    BYTE pad0[0xc];
    int number;
    BYTE pad10[0x44];
    int kind;
    BYTE pad58[0x164 - 0x58];
};
static_assert(sizeof(MissionRecord) == 0x164);
const Var<MissionRecord> kMissionRecords{0x9d0c30};
const Var<char[260]> kMissionMaps{0xa4db84};
const Var<BYTE> kMissionOwnMap{0xa4e5ac}, kMissionFrom{0xa4e5c0};
const Var<char> kMission{0x10de118}; // campaign_index: the one played, from 0

constexpr size_t kMostFile = 512u * 1024 * 1024;
constexpr size_t kMostGameSave = 64u * 1024 * 1024; // the game's own are below 2 MB
constexpr uint32_t kContainer = 0xfedcbaaa; // what a save of the game starts with: its zlib container
constexpr uint32_t kSectionRecords = 4000;

core::diag::Feature g_feature{"saves as .svx: written and read (games/emperor/save_svx)"};
// Its own: a fault in it leaves our own saves written and read, and the game's read as without it.
core::diag::Feature g_checkFeature{"the game's own saves checked before it reads them (games/emperor/save_svx)"};
core::diag::Feature g_menuFeature{"saves as .svx: counted for the campaign menu (games/emperor/save_svx)"};
core::diag::Feature g_repairFeature{"saves as .svx: the records freed by an unfinished save made again "
                                    "(games/emperor/save_svx)"};

using LoadOpen_fn = int(__fastcall *)(void *, void *, const char *, DWORD, void *);
using Object_fn = void *(__cdecl *)();
using IsMulti_fn = int(__fastcall *)(void *, void *);
using Warning_fn = void(__cdecl *)(int, int, int);
using Record_fn = void(__fastcall *)(void *, void *);
using Text_fn = const char *(__cdecl *)();

Originals g_o;

bool g_on = false, g_larger = false, g_writable = true;
bool g_finds = false; // the game's look for the file to load finds ours: the save window may list them
bool g_saves = false; // the game's save comes to us: it never writes a file of its own under a name of ours for it
bool g_lastFailed = false;
save_preview::Walk_fn g_walk = &save_walk::Walk;
std::string g_chosen; // the save window's choice for the next load

// ---- What the game's writing does while it writes for us ----

struct Writing {
    DWORD thread = 0;    // the thread whose failed writes are only noted (0: none)
    bool inGame = false; // the game's save_game_save has not returned
    bool failed = false;
    int cause = 0;
    long error = 0;
};
Writing g_writing;

void __stdcall ThrowFile_detour(int cause, long error, const char *name)
{
    if (g_writing.thread != 0 && g_writing.thread == GetCurrentThreadId()) {
        if (!g_writing.failed) { // the writes after it fail too: only the first says why
            g_writing.failed = true;
            g_writing.cause = cause;
            g_writing.error = error;
        }
        return;
    }
    Original(g_o.throwFile, kThrowFile)(cause, error, name);
}

void RepairBody(void *made)
{
    for (int i = 0; i < kRecordCount; ++i) {
        const DWORD record = kRecords + static_cast<DWORD>(i) * kRecordSize;
        if (*At<volatile DWORD>(record + 4) == 0) {
            Function<Record_fn>(kRecordMake)(At<void>(record), nullptr);
            ++*static_cast<int *>(made);
        }
    }
}

// ---- The game's container ----

uint32_t U32(const unsigned char *p)
{
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

std::string Where(const char *what, size_t pos)
{
    return std::string(what) + " at " + std::to_string(pos);
}

} // namespace

bool ContainerEnd(const unsigned char *data, size_t size, size_t *end, std::string *why)
{
    // The game packs at most 0x8000 bytes at a time into a buffer of 0x8d30; when its compressor fails, the length
    // stays the buffer's and the game writes that.
    constexpr uint32_t kBlock = 0xabcdefff, kMostUnpacked = 0x8000, kRoom = 0x8d30;
    if (!data || size < 4 || U32(data) != kContainer) {
        *why = "not the game's container";
        return false;
    }
    if (size == 4) {
        *why = "no block";
        return false;
    }
    for (size_t pos = 4; pos < size;) {
        if (size - pos < 12 || U32(data + pos) != kBlock) {
            *why = Where("no block header", pos);
            return false;
        }
        const uint32_t packed = U32(data + pos + 4), unpacked = U32(data + pos + 8);
        if (packed < 6 || packed >= kRoom || unpacked == 0 || unpacked > kMostUnpacked) {
            *why = Where("a block's lengths are wrong", pos);
            return false;
        }
        if (packed > size - pos - 12) {
            *why = Where("cut short in the block", pos);
            return false;
        }
        const unsigned char *z = data + pos + 12; // zlib: deflate, and the two bytes a multiple of 31
        if ((z[0] & 0xf) != 8 || (z[0] * 256 + z[1]) % 31 != 0) {
            *why = Where("no zlib stream in the block", pos);
            return false;
        }
        pos += 12 + packed;
    }
    *end = size;
    return true;
}

namespace {

// ---- Writing ----

// Every block of the game's container unpacks to the length it says, with zlib's sum (Adler-32, the last four bytes,
// high byte first), which the decoder does not look at.
bool Unpacks(const std::vector<unsigned char> &d, std::string *why)
{
    size_t end = 0;
    if (!ContainerEnd(d.data(), d.size(), &end, why)) {
        return false;
    }
    std::vector<unsigned char> out(0x8000); // the most a block holds (ContainerEnd)
    for (size_t pos = 4; pos < end;) {
        const uint32_t packed = U32(d.data() + pos + 4), unpacked = U32(d.data() + pos + 8);
        const unsigned char *z = d.data() + pos + 12, *sum = z + packed - 4;
        if (core_zlib_inflate(z, static_cast<int>(packed), out.data(), static_cast<int>(out.size())) !=
            static_cast<int>(unpacked)) {
            *why = Where("a block that does not unpack", pos);
            return false;
        }
        uint32_t a = 1, b = 0;
        for (uint32_t i = 0; i < unpacked; ++i) {
            a = (a + out[i]) % 65521;
            b = (b + a) % 65521;
        }
        if ((b << 16 | a) != (uint32_t{sum[0]} << 24 | uint32_t{sum[1]} << 16 | uint32_t{sum[2]} << 8 | sum[3])) {
            *why = Where("a block whose sum does not match", pos);
            return false;
        }
        pos += 12 + packed;
    }
    return true;
}

// Ours with every section's sum right, or the game's own with every block unpacking.
bool Whole(const std::vector<unsigned char> &d)
{
    std::string why;
    svx::File f;
    return svx::IsOurs(d.data(), d.size(), kMark) ? svx::Parse(d.data(), d.size(), kMark, &f, &why) != svx::Check::Damaged
                                                  : Unpacks(d, &why);
}

bool Whole(const std::string &file)
{
    std::vector<unsigned char> d;
    std::string why;
    return rp::ReadAll(file, kMostFile, &d, &why) && Whole(d);
}

// False: the file is there under its name and could not be renamed. *said: what became of it, for the log.
bool SetAside(const std::string &file, std::string *said)
{
    *said = "\"" + file + "\" ";
    if (!rp::Exists(file)) {
        *said += "is not there";
        return true;
    }
    std::string bak = file + ".bak";
    if (rp::Exists(bak) && !Whole(file) && Whole(bak)) {
        bak = file + ".bad"; // the only good one stays
    }
    bool moved = MoveFileExA(file.c_str(), bak.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!moved && rp::Exists(bak)) { // the .bak may be the one another program holds
        bak = file + ".bad";
        moved = MoveFileExA(file.c_str(), bak.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    if (!moved) {
        *said += "could not be renamed (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    *said += "renamed to \"" + bak + "\"";
    return true;
}

struct WriteArgs {
    const char *path = "";
    DWORD caller = 0;
    SaveGame_fn game = nullptr;
    core::diag::Restore *undo = nullptr;
    int result = 1;
    bool told = false; // the game showed its own message already
    bool placed = false; // the new file is there, whatever comes after
    std::string why;
};

bool WriteFail(WriteArgs *a, const std::string &why)
{
    a->why = why;
    return false;
}

std::string TargetOf(const char *path, DWORD caller)
{
    return files::OursName(path, caller == kLinkedSave ? kLinkedNames : kSaveNames);
}

// The records of a table past the game's count, up to the last one that is not all zeros: how many.
uint32_t ExtraInUse(const LimitTable &t)
{
    const unsigned char *p = At<const unsigned char>(t);
    for (size_t i = static_cast<size_t>(t.Count()) * t.size; i > static_cast<size_t>(t.count) * t.size; --i) {
        if (p[i - 1]) {
            return static_cast<uint32_t>((i - 1) / t.size + 1 - t.count);
        }
    }
    return 0;
}

const LimitTable *const kExtraTables[] = {&lt::kRoutePaths, &lt::kRouteFigures};

bool WriteSteps(WriteArgs *a)
{
    if (rp::Failing(rp::Step::Fault)) {
        // A test of what follows a fault in here: the feature is switched off as by any other fault.
        *static_cast<volatile int *>(nullptr) = 1;
    }
    const bool linked = a->caller == kLinkedSave;
    const std::string target = TargetOf(a->path, a->caller);
    if (target == a->path) {
        return WriteFail(a, "not a name of the game's saves");
    }
    const std::string part = target + ".part";
    rp::Patience patience; // of this save, all its steps together
    rp::ClearAway(part, &patience);

    double ms[5] = {}; // the game's writing, reading it, checking and packing, building the file, the other file
    double at = rp::Now();
    auto lap = [&at](double *into) {
        const double now = rp::Now();
        *into = now - at;
        at = now;
    };

    const bool stays = g_larger && lt::PastTheGame();
    const lt::Lengths lists = lt::LengthsToWrite(stays);

    // The game's own save, without its "Game saved".
    a->undo->Set(kWarnings.ptr(), 0);
    lt::BeginOurWriting(lists);
    g_writing = Writing{};
    g_writing.thread = GetCurrentThreadId();
    g_writing.inGame = true;
    const int wrote = a->game(part.c_str());
    g_writing.inGame = false;
    g_writing.thread = 0;
    lt::EndOurWriting();
    a->undo->Undo();
    lap(&ms[0]);

    std::vector<unsigned char> game;
    std::string why;
    // The failure first: the game returns 0 also when its writes failed.
    const bool read = !g_writing.failed && wrote == 0 && !rp::Failing(rp::Step::Part) &&
                      rp::ReadAll(part, kMostFile, &game, &why, &patience);
    DeleteFileA(part.c_str());
    lap(&ms[1]);
    if (g_writing.failed) {
        return WriteFail(a, "the game could not write " + part + " (cause " + std::to_string(g_writing.cause) +
                                ", Windows error " + std::to_string(g_writing.error) + ")");
    }
    if (wrote != 0) {
        a->told = true;
        return WriteFail(a, "the game could not open " + part);
    }
    if (!read) {
        return WriteFail(a, "part: " + (why.empty() ? std::string("made to fail") : why));
    }
    size_t end = 0;
    if (!ContainerEnd(game.data(), game.size(), &end, &why)) {
        return WriteFail(a, "part: the game's save does not check out: " + why);
    }

    svx::Header h;
    h.flags = stays ? svx::kStaysLarge : 0;
    const lt::Lengths most = lt::Most(g_larger);
    h.limits[0] = static_cast<uint32_t>(most.buildings);
    h.limits[1] = static_cast<uint32_t>(most.figures);
    h.limits[2] = lt::kRouteFigures.Count();
    const lt::Lengths games = lt::Most(false);
    h.highest[0] = lists.buildings > games.buildings ? static_cast<uint32_t>(lists.buildings - 1) : 0;
    h.highest[1] = lists.figures > games.figures ? static_cast<uint32_t>(lists.figures - 1) : 0;
    std::vector<svx::Section> sections;
    sections.push_back(svx::Pack(svx::Kind::Blocks, 0, 0, 0, game.data(), game.size(), nullptr));
    uint32_t extra[2] = {};
    for (int k = 0; k < 2; ++k) {
        const LimitTable &t = *kExtraTables[k];
        extra[k] = ExtraInUse(t);
        const unsigned char *first = At<const unsigned char>(t) + static_cast<size_t>(t.count) * t.size;
        for (uint32_t done = 0; done < extra[k]; done += kSectionRecords) {
            const uint32_t n = std::min(extra[k] - done, kSectionRecords);
            sections.push_back(svx::Pack(svx::Kind::Records, t.address, t.size, t.count + done,
                                         first + static_cast<size_t>(done) * t.size, static_cast<size_t>(n) * t.size,
                                         &core::save::autosave::FastImplode));
        }
    }
    const uint32_t routes = std::max(extra[0], extra[1]);
    h.highest[2] = routes ? lt::kRouteFigures.count + routes - 1 : 0;
    if (!stays && (h.highest[0] || h.highest[1] || h.highest[2])) {
        return WriteFail(a, "records past the game's counts in a city that is not marked as having them");
    }
    lap(&ms[2]);
    const std::vector<unsigned char> file = svx::Build(kMark, h, sections);
    lap(&ms[3]);
    rp::Times wt;
    bool backup = false;
    if (linked && rp::Exists(target)) {
        std::vector<unsigned char> before;
        if (!rp::ReadAll(target, kMostFile, &before, &why, &patience)) {
            return WriteFail(a, "the one there may be good, and no copy of it can be made: " + why);
        }
        backup = svx::IsOurs(before.data(), before.size(), kMark) && Whole(before);
    }
    if (!rp::Write(target, file, backup, &why, &wt, &patience)) {
        return WriteFail(a, why);
    }
    a->placed = true;
    at = rp::Now();
    std::string other = "none";
    if (!linked) {
        const bool player = a->caller == kPlayerSave;
        if (player || core::save::autosave::MayGo(a->path)) {
            other = rp::RemoveOther(a->path, player);
        }
        else if (rp::Exists(a->path)) {
            // Nothing else holds that city: it stays, the older of the two, until the next autosave has made its copy.
            // (Not into the Recycle Bin: Windows may handle messages meanwhile, in the middle of a save the player did not ask for.)
            other = "kept (there is no copy of it)";
        }
        if (rp::Exists(a->path) && !files::MakeNewer(target, a->path)) {
            other += "; it is the later of the two and may be read instead";
        }
    }
    else if (rp::Exists(a->path)) { // the game's own, from before ours: kept beside it, never read again
        SetAside(a->path, &other);
    }
    lap(&ms[4]);
    const double ours = ms[1] + ms[2] + ms[3] + wt.write + wt.flush + wt.readBack + wt.replace + ms[4];
    core_log("larger saves: times (ms) for \"%s\": the game's writing %.1f; ours %.1f: reading it %.1f, checking and "
             "packing %.1f, building %.1f, writing %.1f, flushing %.1f, reading back %.1f, putting in place %.1f, the "
             "other file %.1f",
             target.c_str(), ms[0], ours, ms[1], ms[2], ms[3], wt.write, wt.flush, wt.readBack, wt.replace, ms[4]);
    core_log("larger saves: \"%s\" saved (%lu bytes, %u sections; lists of %d buildings and %d figures; extra routes in "
             "use: paths %u, figures %u; highest numbers past the game's %lu, %lu, %lu%s); \"%s\": %s",
             target.c_str(), static_cast<unsigned long>(file.size()), static_cast<unsigned>(sections.size()),
             lists.buildings, lists.figures, extra[0], extra[1], static_cast<unsigned long>(h.highest[0]),
             static_cast<unsigned long>(h.highest[1]), static_cast<unsigned long>(h.highest[2]),
             stays ? "; marked as past the game's counts" : "", a->path, other.c_str());
    Function<Warning_fn>(kWarningShow)(kGameSaved, 0, 0);
    a->result = 0;
    return true;
}

void WriteBody(void *p)
{
    WriteArgs *a = static_cast<WriteArgs *>(p);
    if (!WriteSteps(a)) {
        a->result = 1;
    }
}

int Write(const char *path, DWORD caller, SaveGame_fn game)
{
    core::diag::Restore undo;
    WriteArgs a;
    a.path = path;
    a.caller = caller;
    a.game = game;
    a.undo = &undo;
    if (!core::diag::Guarded(g_feature, &WriteBody, &a, &undo)) {
        a.result = a.placed ? 0 : 1; // in place it was read back before, so it is this city
        a.told = false;
        a.why = "a fault while writing it; the .svx writer is off from now on";
        if (a.placed) {
            core_log("larger saves: \"%s\" saved; a fault after its file was in place", path);
        }
        const bool inGame = g_writing.inGame;
        g_writing = Writing{};
        lt::EndOurWriting();
        if (inGame) { // the game's own save was left halfway: what it frees and makes again around its writing
            int made = 0;
            const bool ok = core::diag::Guarded(g_repairFeature, &RepairBody, &made);
            core_log("larger saves: the game's save was left unfinished: %d record(s) made again%s; its unfinished "
                     "file may stay until the game ends",
                     made, ok ? "" : ", then a fault");
        }
    }
    if (a.result != 0) {
        core_log("larger saves: \"%s\" NOT saved: %s; a file of that name stays as it was", path, a.why.c_str());
        if (!a.told && caller != kLinkedSave) { // (that one: TakeCityNotKept)
            notice::Post(notice::kGameNotSaved, true);
        }
        DeleteFileA((TargetOf(path, caller) + ".part").c_str());
    }
    return a.result;
}

bool Multiplayer()
{
    return Function<IsMulti_fn>(kIsMulti)(Function<Object_fn>(kMultiState)(), nullptr) != 0;
}

// The game's own save: never of a city past the game's counts (the player is told refused).
int GameWay(const char *path, SaveGame_fn game, const char *why, const core::lang::Str *refused)
{
    if (path && IsStandIn(path)) { // the game would write a file of that name
        core_log("larger saves: \"%s\" NOT saved: %s, and the game cannot write a file of that file's own name", path, why);
        notice::Post(notice::kGameNotSaved, true);
        return 1;
    }
    core_log("larger saves: \"%s\" left to the game's own save: %s", path ? path : "", why);
    const int r = g_larger ? lt::SaveAsTheGame(game, path, refused) : game(path);
    core_log("larger saves: \"%s\" %s", path ? path : "",
             r == 0 ? "saved by the game" : "NOT saved: the game could not open it, or the city is too large for it");
    return r;
}

// ---- The city kept for a later mission ----
//
// No save has it with it, and the mission that starts with it can be several later: the file itself is all there is.

// The files whose city could not be kept, while what is there under these names, an earlier city, cannot be renamed
// either (another program holds it). An empty file beside it says the same after a restart of the game; the list is for
// when that one cannot be made.
std::vector<std::string> g_oldCities;

std::string OldMark(const std::string &path)
{
    return files::OursName(path, kLinkedNames) + ".old";
}

bool IsOldCity(const std::string &path)
{
    if (rp::Exists(OldMark(path))) {
        return true;
    }
    for (const std::string &s : g_oldCities) {
        if (_stricmp(s.c_str(), path.c_str()) == 0) {
            return true;
        }
    }
    return false;
}

void ForgetOldCity(const std::string &path)
{
    std::erase_if(g_oldCities, [&](const std::string &s) { return _stricmp(s.c_str(), path.c_str()) == 0; });
    DeleteFileA(OldMark(path).c_str());
}

bool WrittenAfter(const std::string &file, const std::string &other)
{
    WIN32_FILE_ATTRIBUTE_DATA a{}, b{};
    return GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &a) &&
           GetFileAttributesExA(other.c_str(), GetFileExInfoStandard, &b) &&
           CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) > 0;
}

// Whether a later mission of the campaign goes on with the city of the one just won, found as the game finds the name of
// its file. True also when the campaign's record is not as known.
bool LaterMissionUses()
{
    auto of = [](int k) { // the mission with the map k is played on; -1: none
        return campaign_file::CityOf(At<unsigned char>(kMissionOwnMap.address), At<const char[260]>(kMissionMaps.address),
                                     At<unsigned char>(kMissionFrom.address), k);
    };
    int last = -1;
    for (int k = 0; k < kMissions; ++k) {
        if (kMissionRecords.ptr()[k].number != k + 1) {
            return true;
        }
        if (last < 0 && kMissionRecords.ptr()[k].kind == 3) {
            last = k;
        }
    }
    const int won = *kMission;
    if (won < 0 || won > last || of(won) < 0) {
        return true;
    }
    for (int k = won + 1; k <= last; ++k) {
        if (of(k) == of(won)) {
            return true;
        }
    }
    return false;
}

bool g_cityNotKept = false, g_cityNeedsRestart = false; // for TakeCityNotKept

// The city of a mission that was won was not kept. An earlier one under its name (of another time the campaign was
// played, or of the mission before it in the same city) must not be what a later mission starts with: it is renamed,
// now or, when that fails, as soon as it is asked for again. False: it is still there.
bool KeepFromOldCity(const std::string &path)
{
    const std::string mark = OldMark(path);
    bool gone = true;
    std::string log;
    for (const std::string &file : {files::OursName(path, kLinkedNames), path}) {
        std::string said;
        if (WrittenAfter(file, mark)) { // by the game while our DLL was away: not the earlier one
            said = "\"" + file + "\" is a later one";
        }
        else {
            gone = SetAside(file, &said) && gone;
        }
        log += "; " + said;
    }
    core_log("larger saves: the city of this mission was not kept; one of an earlier time is not read in its place%s",
             log.c_str());
    if (gone) {
        ForgetOldCity(path);
    }
    else if (!IsOldCity(path)) {
        g_oldCities.push_back(path);
        const HANDLE h = CreateFileA(mark.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                     nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
        else {
            core_log("larger saves: \"%s\" cannot be made (error %lu): known only in this run", mark.c_str(),
                     GetLastError());
        }
    }
    return gone;
}

// That city written by the game itself, our writer being off after a fault: beside the one there is, and checked before
// it takes its place. The game empties the file first and does not look at whether its writing worked.
int GameLinked(const char *path, SaveGame_fn game)
{
    const std::string part = std::string(path) + ".part";
    DeleteFileA(part.c_str());
    core::diag::Restore undo;
    undo.Set(kWarnings.ptr(), 0); // its "Game saved" comes before that is known
    g_writing = Writing{};
    g_writing.thread = GetCurrentThreadId();
    const int wrote = GameWay(part.c_str(), game, "our writer is off after a fault", nullptr);
    g_writing.thread = 0;
    undo.Undo();
    std::vector<unsigned char> bytes;
    std::string why = "the game did not write it";
    size_t end = 0;
    bool ok = false;
    if (g_writing.failed) {
        why = "the game could not write it (Windows error " + std::to_string(g_writing.error) + ")";
    }
    else {
        ok = wrote == 0 && rp::ReadAll(part, kMostFile, &bytes, &why) &&
             ContainerEnd(bytes.data(), bytes.size(), &end, &why);
    }
    std::string aside;
    if (ok && !SetAside(path, &aside)) { // renamed: that needs no room on the disk
        why = "the one there: " + aside;
        ok = false;
    }
    if (ok && !MoveFileExA(part.c_str(), path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        why = "it cannot take its place (error " + std::to_string(GetLastError()) + ")";
        ok = false;
    }
    if (!ok) {
        DeleteFileA(part.c_str());
        core_log("larger saves: \"%s\" NOT saved: %s", path, why.c_str());
        return 1;
    }
    // Ours of the name is the older one now; of the same second it would be the one read.
    SetAside(files::OursName(path, kLinkedNames), &aside);
    core_log("larger saves: \"%s\" saved by the game; %s", path, aside.c_str());
    Function<Warning_fn>(kWarningShow)(kGameSaved, 0, 0);
    return 0;
}

int __cdecl SaveGame_detour(const char *path)
{
    return Save(path, GameAddress(__builtin_return_address(0)), Original(g_o.saveGame, kSaveGame));
}

// ---- Reading ----

// LimitsOff: the larger tables are not there in this run. DiskFull: the file the reading writes first could not be
// written. InUse: the file could not be opened or read. Restart: our reader is off in this run.
enum class Refusal { None, LimitsOff, Newer, Damaged, DiskFull, InUse, Restart };

const core::lang::Str &RefusalText(Refusal r)
{
    switch (r) {
    case Refusal::LimitsOff: return notice::kSaveNeedsLargerLimits;
    case Refusal::Newer: return notice::kSaveFromNewerVersion;
    case Refusal::DiskFull: return notice::kSaveDiskFull;
    case Refusal::InUse: return notice::kSaveInUse;
    case Refusal::Restart: return notice::kSaveRestart;
    default: return notice::kSaveDamaged;
    }
}

struct Records {
    const LimitTable *table;
    uint32_t first;
    std::vector<unsigned char> bytes;
};

// The file of ours the game reads now, from its checking to the game's closing it.
struct Pending {
    bool active = false, done = false; // done: game_serialize returned from it
    bool stays = false;
    bool linked = false;
    bool copy = false; // the game's own save: the part is a copy of it, for the name's sake (not active then)
    std::string path, part;
    std::vector<Records> records;
    double checked = 0, start = 0; // ms spent on checking it; when the game was given it
};
Pending g_pending;
bool g_checkFaultForTest = false;
std::string g_loadPath;
rp::Held g_held; // the game's own save, while the game reads it

struct LoadArgs {
    std::string path; // the file read (after the choice of the two)
    std::string chosen; // the player's, or ""
    const files::Pair *names = nullptr;
    bool ours = false;
    Refusal refusal = Refusal::None;
    std::string why;
    Pending pending;
    std::vector<unsigned char> data, stream; // the file, and the game's save in it unpacked
    svx::File file;                          // its parts, in data
    const svx::SectionView *game = nullptr;
};

Refusal Refuse(LoadArgs *a, Refusal r, const std::string &why)
{
    a->refusal = r;
    a->why = why;
    return r;
}

// Everything checked and unpacked; nothing of the game touched, nothing written.
Refusal CheckOurs(LoadArgs *a)
{
    std::string why;
    std::vector<unsigned char> &data = a->data, &stream = a->stream;
    svx::File &f = a->file;
    if (!rp::ReadAll(a->path, kMostFile, &data, &why)) {
        return Refuse(a, Refusal::InUse, why);
    }
    switch (svx::Parse(data.data(), data.size(), kMark, &f, &why)) {
    case svx::Check::Ok: break;
    case svx::Check::Newer: return Refuse(a, Refusal::Newer, why);
    default: return Refuse(a, Refusal::Damaged, why);
    }
    a->pending.stays = (f.header.flags & svx::kStaysLarge) != 0;
    if (!g_larger && a->pending.stays) {
        return Refuse(a, Refusal::LimitsOff, "the city had more than the game's counts; the larger tables are off");
    }
    // More than the larger tables hold: written by a version with larger ones.
    const Refusal tooLarge = g_larger ? Refusal::Newer : Refusal::LimitsOff;
    const lt::Lengths most = lt::Most(g_larger);
    const uint32_t counts[3] = {static_cast<uint32_t>(most.buildings), static_cast<uint32_t>(most.figures),
                                lt::kRouteFigures.Count()};
    for (int i = 0; i < 3; ++i) {
        if (f.header.highest[i] >= counts[i]) {
            return Refuse(a, tooLarge, "highest number " + std::to_string(f.header.highest[i]) + " of kind " +
                                           std::to_string(i) + ", there is room for " + std::to_string(counts[i]));
        }
    }
    const svx::SectionView *&game = a->game;
    int saves = 0;
    for (const svx::SectionView &s : f.sections) {
        if (s.kind == svx::Kind::Blocks) {
            ++saves;
            game = &s;
        }
        else if (s.kind == svx::Kind::Records) {
            const LimitTable *t = nullptr;
            for (const LimitTable *e : kExtraTables) {
                t = e->address == s.table ? e : t;
            }
            const uint64_t n = s.recordSize ? s.unpacked / s.recordSize : 0;
            if (!t || s.recordSize != t->size || n * s.recordSize != s.unpacked) {
                return Refuse(a, Refusal::Damaged, "records of an unknown table " + std::to_string(s.table));
            }
            if (s.first < t->count || s.first + n > t->Count()) {
                return Refuse(a, tooLarge, "records from " + std::to_string(s.first) + " do not fit");
            }
            Records r{t, s.first, {}};
            if (!svx::Unpack(s, &r.bytes, &why)) {
                return Refuse(a, Refusal::Damaged, why);
            }
            a->pending.records.push_back(std::move(r));
        }
        // Other kinds: from a newer writer that this one may read (its oldest reader says so); left out.
    }
    if (saves != 1 || game->packing != svx::Packing::Raw) {
        return Refuse(a, Refusal::Damaged, std::to_string(saves) + " saves of the game in it");
    }
    // Every block unpacked: the game does not look at its unpacker's answer, and it ends when the data does not make
    // sense to it, after it has cleared the city.
    size_t end = 0;
    if (!ContainerEnd(game->data, game->size, &end, &why) ||
        !save_preview::Unpack(game->data, game->size, &stream, &why)) {
        return Refuse(a, Refusal::Damaged, "the game's save in it: " + why);
    }
    // The lists' own lengths, where the stream can be followed that far (0: it could not).
    save_preview::Walked walked;
    std::string walkWhy;
    g_walk(stream, &walked, &walkWhy);
    if (walked.buildingCount > counts[0] || walked.figureCount > counts[1]) {
        return Refuse(a, tooLarge, "lists of " + std::to_string(walked.buildingCount) + " buildings and " +
                                       std::to_string(walked.figureCount) + " figures");
    }
    return Refusal::None;
}

// The same, and the game's save as a file for the game.
Refusal Prepare(LoadArgs *a)
{
    const double start = rp::Now();
    if (CheckOurs(a) != Refusal::None) {
        return a->refusal;
    }
    std::string why;
    const svx::SectionView *game = a->game;
    a->pending.part = a->path + ".part";
    if (!rp::Write(a->pending.part, std::vector<unsigned char>(game->data, game->data + game->size), false, &why)) {
        return Refuse(a, Refusal::DiskFull, "cannot write " + a->pending.part + ": " + why);
    }
    a->pending.path = a->path;
    a->pending.checked = rp::Now() - start;
    return Refusal::None;
}

// Never for the game, which would clear the city first. Its own saves start with its container's number (compared at
// 0x447d01); what does not, it reads as a very old save.
bool MayBeOurs(const std::string &path)
{
    return files::MayBeOurs(path, kMark, [](uint32_t first) { return first == kContainer; });
}

// The mission's record in a save: item 17 of the stream (0xc5cae0) has it 9 bytes earlier than the memory, and stands at
// a fixed distance from the stream's end (items 17 to 20 and those from 21 on have fixed lengths).
constexpr size_t kFromItem17 = 40942 + 2383192, kRecordInItem = 0xc5cee4 - 0xc5cae0 - 9;

constexpr int kVersion = 0x13; // the first word of a save of this version of the game; it still reads older ones

void TakeMission(const std::vector<unsigned char> &stream, Blocks *out)
{
    if (stream.size() < kFromItem17) {
        return;
    }
    const unsigned char *record = stream.data() + stream.size() - kFromItem17 + kRecordInItem;
    const campaign_file::Mission m = campaign_file::ReadMission(record);
    if (m.number >= 1 && m.number <= campaign_file::kMissions && !m.title.empty()) {
        out->mission.assign(record, record + campaign_file::kMissionSize);
    }
}

void PrepareBody(void *p)
{
    LoadArgs *a = static_cast<LoadArgs *>(p);
    a->path = files::Pick(a->path, a->chosen, *a->names);
    a->ours = MayBeOurs(a->path);
    if (Unclear(a->path)) { // before anything else: whichever file it is, it may not be the player's
        a->refusal = Refusal::Restart;
        a->why = "its name for the game is not that of one file only";
    }
    else if (a->ours) {
        Prepare(a);
    }
    else if (IsStandIn(a->path) && rp::Exists(a->path)) {
        a->pending.copy = true;
        a->pending.path = a->path;
        a->pending.part = a->path + ".part";
        bool read = false;
        if (rp::LongerThan(a->path, kMostGameSave)) {
            a->refusal = Refusal::Damaged;
            a->why = "far longer than any save of the game";
        }
        else if (!rp::Copy(a->path, a->pending.part, kMostGameSave, &read, &a->why)) {
            a->refusal = read ? Refusal::DiskFull : Refusal::InUse;
        }
    }
}

// HoldRefusal: asked for the next read; holding during that read; what it left.
bool g_holdNext = false, g_holding = false, g_refused = false;
RefusedSave g_refusal;

// Why a save was not read: kept for who asked for the read, else a notice.
void TellRefusal(const std::string &path, const core::lang::Str &why, bool emptied)
{
    if (g_holding) {
        g_refused = true;
        g_refusal.path = path;
        g_refusal.why = &why;
        g_refusal.emptied = emptied;
        return;
    }
    notice::Post(why, true);
}

void Refused(const LoadArgs &a, const char *follows)
{
    core_log("larger saves: \"%s\" not read: %s; %s", a.path.c_str(), a.why.c_str(), follows);
    TellRefusal(a.path, RefusalText(a.refusal), false);
}

// The file for the game when it asks for path (chosen: the player's choice, or ""): false when it is refused (told
// already). *use: the path to open.
bool Choose(const char *path, const std::string &chosen, const files::Pair &names, const char *follows,
            std::string *use)
{
    if (g_pending.copy || g_pending.active) { // an error in the game ended the load before this one
        if (g_pending.active) {
            lt::RouteItemsAsTheGame(false);
        }
        DeleteFileA(g_pending.part.c_str());
        g_pending = Pending{};
    }
    LoadArgs a;
    a.path = path;
    a.chosen = chosen;
    a.names = &names;
    if (!core::diag::Enabled(g_feature) || !core::diag::Guarded(g_feature, &PrepareBody, &a)) {
        // Off after a fault: ours are still kept from the game, which would read them as a very old save.
        g_pending = Pending{};
        *use = files::Pick(path, chosen, names);
        if (!MayBeOurs(*use) && !Unclear(*use) && !(IsStandIn(*use) && rp::Exists(*use))) {
            return true;
        }
        a.path = *use;
        a.refusal = Refusal::Restart;
        a.why = "reading our files is off in this run";
        Refused(a, follows);
        return false;
    }
    if (a.refusal != Refusal::None) {
        Refused(a, follows);
        return false;
    }
    *use = a.path;
    if (a.pending.copy) {
        g_pending = std::move(a.pending);
        *use = g_pending.part;
    }
    else if (a.ours) {
        g_pending = std::move(a.pending);
        g_pending.active = true;
        g_pending.linked = &names == &kLinkedNames;
        *use = g_pending.part;
        lt::RouteItemsAsTheGame(true);
        g_pending.start = rp::Now();
    }
    return true;
}

// What the game would read of a damaged save of its own is a part of a city, or it ends, and it has cleared the city it
// had either way: so every block of the file it is about to be given is unpacked first.
struct GameSaveCheck {
    std::string path;
    Refusal refusal = Refusal::None;
    std::string why;
    double ms = 0;
};

// One without the container the game reads as it is, and its first word is the version then: 0xd to 0x13 (the jump table
// 0x533eb0) or an older one (0x533546). What is in those is not known here: taken as good.
bool GameReads(const std::vector<unsigned char> &d, std::string *why)
{
    if (d.size() >= 4 && U32(d.data()) != kContainer) {
        const uint32_t version = U32(d.data()) & 0xffff;
        if (version == 0 || version > kVersion) {
            *why = "it does not start as a save of the game does";
            return false;
        }
        return true;
    }
    return Unpacks(d, why);
}

void CheckGamesBody(void *p)
{
    GameSaveCheck &c = *static_cast<GameSaveCheck *>(p);
    const double start = rp::Now();
    if (g_checkFaultForTest) {
        *static_cast<volatile int *>(nullptr) = 1;
    }
    std::vector<unsigned char> d;
    if (rp::LongerThan(c.path, kMostGameSave)) {
        c.refusal = Refusal::Damaged;
        c.why = "far longer than any save of the game";
    }
    else if (!rp::ReadAll(c.path, kMostGameSave, &d, &c.why)) {
        c.refusal = Refusal::InUse;
    }
    else if (!GameReads(d, &c.why)) {
        c.refusal = Refusal::Damaged;
    }
    c.ms = rp::Now() - start;
}

// Only of a save: the same function of the game reads a campaign's file, the same container with more after it.
Refusal CheckGames(const std::string &path, std::string *why)
{
    const bool save = files::EndsWith(path, kSaveNames.game) || files::EndsWith(path, kSaveNames.ours) || g_pending.copy;
    if (!save || !core::diag::Enabled(g_checkFeature) || !rp::Exists(path)) {
        return Refusal::None;
    }
    GameSaveCheck c;
    c.path = path;
    if (!core::diag::Guarded(g_checkFeature, &CheckGamesBody, &c)) {
        return Refusal::None; // the game's to read, as it was before
    }
    if (c.refusal == Refusal::None) {
        core_log("larger saves: \"%s\", the game's own save, unpacks (checked in %.1f ms)", path.c_str(), c.ms);
    }
    *why = c.why;
    return c.refusal;
}

// The game is done with the file it was given. opened: it says that it could open it.
void Finish(const char *what, bool opened)
{
    if (g_pending.copy) {
        DeleteFileA(g_pending.part.c_str());
        core_log("larger saves: \"%s\" was given to the game as a copy", g_pending.path.c_str());
        g_pending = Pending{};
        return;
    }
    if (!g_pending.active) {
        return;
    }
    lt::RouteItemsAsTheGame(false);
    DeleteFileA(g_pending.part.c_str());
    if (g_pending.done) {
        core_log("larger saves: \"%s\" read (%u sections of extra routes%s); times (ms): checking it %.1f, the game's "
                 "reading %.1f",
                 g_pending.path.c_str(), static_cast<unsigned>(g_pending.records.size()),
                 g_pending.stays ? "; marked as past the game's counts" : "", g_pending.checked,
                 rp::Now() - g_pending.start);
    }
    else {
        core_log("larger saves: \"%s\": the game did not read it (%s)", g_pending.path.c_str(), what);
        if (!g_pending.linked) { // the game has emptied the city already
            TellRefusal(g_pending.path, opened ? notice::kSaveDamaged : notice::kSaveInUse, true);
        }
    }
    g_pending = Pending{};
}

void AfterSerializeBody(void *)
{
    if (g_pending.stays) { // first: a fault below must not let the city go for one of the game's size
        lt::MarkPastTheGame();
    }
    // Reading the building list cleared the routes from the game's count on; nothing else may have taken one since.
    int taken = 0;
    for (const LimitTable *t : kExtraTables) {
        taken += static_cast<int>(ExtraInUse(*t));
    }
    if (taken) {
        core_log("larger saves: %d extra route(s) already in use before the file's are put back", taken);
    }
    for (const Records &r : g_pending.records) {
        std::memcpy(At<unsigned char>(*r.table) + static_cast<size_t>(r.first) * r.table->size, r.bytes.data(),
                    r.bytes.size());
    }
}

int __cdecl Serialize_detour(void *archive, int headOnly)
{
    const int r = Original(g_o.serialize, kSerialize)(archive, headOnly);
    const bool storing = (static_cast<const DWORD *>(archive)[0x14 / 4] & 1) == 0;
    if (g_pending.active && !g_pending.done && !storing && (headOnly & 0xff) == 0) {
        g_pending.done = true;
        if (!core::diag::Guarded(g_feature, &AfterSerializeBody, nullptr)) {
            core_log("larger saves: a fault while putting the extra routes back: the city may lack some");
        }
    }
    return r;
}

// The last mission start that had no city to start with.
struct NoCity {
    bool now = false;      // during this start the game did not get the file
    bool atBriefing = false; // the game goes to the campaign menu after it: for TakeNoCity
    RefusedSave refused;   // why nullptr: there is no such file
};
NoCity g_noCity;

// The game opens this file for itself alone (0x77c239, the mode it asks with is 0) and only once. A virus scanner or a
// backup looks at a file just when it has been written, and the mission that goes on with the city then does not start,
// with nothing to click for another try. So others may read it (shareDenyWrite), and one in use is waited for.
constexpr DWORD kOthersMayRead = 0x20;

int __fastcall OpenLinked(void *file, void *, const char *path, DWORD mode, void *exception)
{
    const LoadOpen_fn open = Function<LoadOpen_fn>(kFileOpen);
    std::string use;
    int r = 0;
    g_noCity.refused = RefusedSave{path ? path : "", nullptr};
    if (!path) { // the campaign has no name for it
        r = open(file, nullptr, path, mode, exception);
    }
    else if (IsOldCity(path) && !KeepFromOldCity(path)) {
        core_log("larger saves: \"%s\" not read: the city of that mission could not be kept, what is there is an earlier "
                 "one; the game goes on as when the file is not there", path);
    }
    else {
        rp::Patience patience; // for the city's file, and the game's open; the file made of it has its own (rp::Write)
        rp::Held held;         // from the check until the game has it open, nobody else writes it or has it alone
        const std::string there = files::Pick(path, "", kLinkedNames);
        if (rp::Exists(there)) {
            patience.Try([&] { return held.Open(there, false, nullptr) == rp::Held::State::Open; });
        }
        g_holding = g_o.missionBegin != nullptr; // else nobody asks for the reason: a notice
        g_refused = false;
        const bool given = Choose(path, "", kLinkedNames, "the game goes on as when the file is not there", &use);
        g_holding = false;
        if (std::exchange(g_refused, false)) {
            g_noCity.refused = std::exchange(g_refusal, RefusedSave{});
        }
        if (given) { // (when it fails, the error is that of the game's CreateFileA: 0x77c288 only returns after it)
            patience.Try([&] {
                r = open(file, nullptr, use.c_str(), mode | kOthersMayRead, exception);
                return r != 0;
            });
        }
        if (given && r == 0 && rp::Exists(use)) {
            g_noCity.refused = RefusedSave{use, &notice::kSaveInUse};
        }
        if (patience.Waited() > 0) {
            core_log("larger saves: \"%s\", or the file made of it for the game, was in use by another program or may not "
                     "be read: waited %.0f ms, %s",
                     there.c_str(), patience.Waited(), r != 0 ? "then opened" : "and not opened");
        }
    }
    g_noCity.now = r == 0;
    return r;
}

int MissionBegin(DWORD caller)
{
    g_noCity = NoCity{};
    const int r = Original(g_o.missionBegin, kMissionBegin)();
    Finish("the start of a mission", true); // its file is closed by now
    if (g_noCity.now && (r & 0xff) == 0) {
        core_log("larger saves: the mission does not start: \"%s\": %s", g_noCity.refused.path.c_str(),
                 g_noCity.refused.why ? g_noCity.refused.why->english : "there is no such file");
        if (caller == kBriefingBegin) {
            g_noCity.atBriefing = true;
        }
        else if (g_noCity.refused.why) {
            notice::Post(*g_noCity.refused.why, true);
        }
    }
    return r;
}

int __cdecl MissionBegin_detour()
{
    return MissionBegin(GameAddress(__builtin_return_address(0)));
}

// ---- The places that look for a save ----

int __cdecl Exists_either(const char *path)
{
    return files::ExistsEither(path, Function<files::Exists_fn>(kFileExists), kSaveNames);
}

void *__cdecl Open_either(const char *path, const char *mode)
{
    return files::OpenEither(path, mode, Function<files::Open_fn>(kFopen), kSaveNames);
}

// The two calls of the command line. Without our reader (a hook missing, or off after a fault) only the game's own
// answer: a file it cannot read is left out, as a file that is not there is.
struct StartExists {
    const char *path;
    int there = 0;
};

void StartExistsBody(void *p)
{
    StartExists *s = static_cast<StartExists *>(p);
    const std::string ours = files::OursName(s->path, kSaveNames);
    s->there = files::EndsWith(ours, files::kSave) && rp::Exists(ours) ? 1 : 0;
}

int __cdecl Start_exists(const char *path)
{
    const int there = Function<files::Exists_fn>(kFileExists)(path);
    StartExists s{path};
    if (there != 0 || !Reading() || !core::diag::Guarded(g_feature, &StartExistsBody, &s)) {
        return there;
    }
    return s.there;
}

int __cdecl Start_extension(const char *extension, const char *wanted)
{
    return Reading() ? files::CompareEither(extension, wanted, kSaveNames) : _stricmp(extension, wanted);
}

std::string WithSlash(const char *folder)
{
    return core::save::file_names::WithSeparator(folder ? folder : "");
}

void CampaignMenuBody(void *)
{
    if (*kAnySaves == 0 && files::AnyWith(WithSlash(Function<Text_fn>(kSaveDir)()), files::kSave)) {
        *kAnySaves = 1;
    }
}

void __cdecl CampaignMenu_detour()
{
    Original(g_o.campaignMenu, kCampaignMenu)();
    // Also while ours are not read: without this button a player who has only those never hears why.
    if (Lists()) {
        core::diag::Guarded(g_menuFeature, &CampaignMenuBody, nullptr);
    }
}

void RemoveOursBody(void *p)
{
    const std::string folder = static_cast<const char *>(p);
    // Also what is left of the game's own: those whose names it could not have.
    const files::Removed r = files::RemoveOurs(
        folder, {".svx", ".svx.tmp", ".svx.part", ".svx.part.tmp", ".sav", ".sav.tmp", ".sav.part", ".sav.part.tmp",
                 ".svc", ".svc.tmp", ".svc.part", ".svc.bak", ".svc.bad", ".svc.old", ".dat.part", ".dat.bak", ".dat.bad"});
    if (r.deleted || r.kept) {
        core_log("larger saves: the player's folder \"%s\" is deleted: %d file(s) the game left deleted%s", folder.c_str(),
                 r.deleted, r.kept ? ", some could not be" : "");
    }
}

BOOL __stdcall RemoveFolder_also_ours(const char *folder)
{
    if (folder && core::diag::Enabled(g_feature)) {
        core::diag::Guarded(g_feature, &RemoveOursBody, const_cast<char *>(folder));
    }
    return RemoveDirectoryA(folder);
}

// ---- The export ----

// The game's own save in a file of ours, when the game could have written it for that city. Nothing unpacked.
sh::Exportable Inside(const std::vector<unsigned char> &file, files::GameSave *save, std::string *why)
{
    const lt::Lengths games = lt::Most(false);
    static const files::GameFormat kFormat(kMark, static_cast<uint32_t>(games.buildings),
                                           static_cast<uint32_t>(games.figures), lt::kRouteFigures.count, &ContainerEnd);
    if (!svx::IsOurs(file.data(), file.size(), kMark)) {
        *why = "not a file of ours";
        return sh::Exportable::Damaged;
    }
    switch (files::FindGameSave(kFormat, file.data(), file.size(), save, nullptr, why)) {
    case files::Contents::GameSave: return sh::Exportable::Yes;
    case files::Contents::WentPast: return sh::Exportable::WentPast;
    default: return sh::Exportable::Damaged;
    }
}

// The lists in the game's save as long as the game's own: it reads longer ones by cutting them short, silently. Lengths
// that cannot be followed to are not known, which stops nothing (a load takes such a file too).
bool ListsAsTheGames(const std::string &path, const files::GameSave &save, std::string *why)
{
    std::vector<unsigned char> stream;
    if (!save_preview::Unpack(save.data, save.size, &stream, why)) {
        return false;
    }
    save_preview::Walked walked;
    std::string walkWhy;
    g_walk(stream, &walked, &walkWhy);
    const lt::Lengths games = lt::Most(false);
    const size_t want[2] = {static_cast<size_t>(games.buildings), static_cast<size_t>(games.figures)};
    const size_t got[2] = {walked.buildingCount, walked.figureCount};
    for (int i = 0; i < 2; ++i) {
        if (got[i] == 0) {
            core_log("larger saves: the export of \"%s\": the length of list %d is not known (%s)", path.c_str(), i,
                     walkWhy.c_str());
        }
        else if (got[i] != want[i]) {
            *why = "list " + std::to_string(i) + " has " + std::to_string(got[i]) + " entries, the game's " +
                   std::to_string(want[i]);
            return false;
        }
    }
    return true;
}

size_t Differing(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b)
{
    size_t n = a.size() > b.size() ? a.size() - b.size() : b.size() - a.size();
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        n += a[i] != b[i];
    }
    return n;
}

// The game's own save of the city, without its "Game saved".
bool SavedByTheGame(const std::string &path, std::vector<unsigned char> *bytes, std::string *why)
{
    core::diag::Restore undo;
    undo.Set(kWarnings.ptr(), 0);
    const int r = GameWay(path.c_str(), Original(g_o.saveGame, kSaveGame), "the export's check",
                          &notice::kCityTooLargeToSave);
    undo.Undo();
    if (r != 0) {
        *why = "the game did not write " + path;
        return false;
    }
    return rp::ReadAll(path, kMostFile, bytes, why);
}

bool PatchCall(const Site &s, const void *target, size_t bytes = 5)
{
    BYTE code[6] = {0xe8, 0, 0, 0, 0, 0x90}; // call ours; a nop after a call of six bytes
    const DWORD at = s.address + g_imageShift;
    const DWORD rel = reinterpret_cast<DWORD>(target) - (at + 5);
    std::memcpy(code + 1, &rel, 4);
    return PatchCode(at, code, bytes);
}

const Site *const kSites[] = {&kSaveGame,   &kSerialize,    &kThrowFile,  &kFileOpen,     &kMissionBegin,
                              &kLinkedOpenCall, &kExistsCall, &kOverCall, &kReplayCall,   &kResumeCall,
                              &kFileExists, &kFopen,        &kCampaignMenu, &kRemoveFolderCall, &kSaveDir,
                              &kMultiState, &kIsMulti,      &kWarningShow, &kRecordMake,   &kStartExistsCall,
                              &kStartExtensionCall};

} // namespace

bool Wanted()
{
    constexpr DWORD kChars = 1024; // a test runner pads its variables to one length
    static wchar_t v[kChars];
    DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_SAVE_SVX", v, kChars);
    if (n == 0 || n >= kChars) {
        return true;
    }
    while (n > 0 && v[n - 1] == L' ') {
        --n;
    }
    v[n] = 0;
    return std::wcscmp(v, L"off") != 0;
}

bool SitesMatch()
{
    for (const Site *s : kSites) {
        if (!Matches(*s)) {
            core_log("larger saves: %s at 0x%lx does not match the known Emperor.exe", s->name,
                     static_cast<unsigned long>(s->address));
            return false;
        }
    }
    return true;
}

// The places that look for a save, once the hooks a load needs are in (reads) or not. Loading itself is hooked.
bool PatchLooks(bool reads)
{
    bool ok = reads;
    if (!reads) {
        core::diag::Disable(g_feature, "a hook could not be installed");
    }
    // Also when ours are not read in this run: the load then refuses them and the player is told to start the game again,
    // where the game alone would say that there is no such save.
    for (const Site *s : {&kOverCall, &kReplayCall, &kResumeCall}) {
        ok = PatchCall(*s, reinterpret_cast<const void *>(&Open_either)) && ok;
    }
    g_finds = PatchCall(kExistsCall, reinterpret_cast<const void *>(&Exists_either));
    ok = g_finds && ok;
    // The extension first: while only one of the two is in, a ".svx" is still left out.
    ok = PatchCall(kStartExtensionCall, reinterpret_cast<const void *>(&Start_extension)) &&
         PatchCall(kStartExistsCall, reinterpret_cast<const void *>(&Start_exists)) && ok;
    return ok;
}

bool Attach(bool larger, bool writable)
{
    g_larger = larger;
    g_writable = writable;
    const bool match = SitesMatch();
    // First what keeps a file of ours from the game, which would read it as a very old save.
    if (!emperor::game_load::HookLoading()) {
        core_log("larger saves: loading is not hooked: a .svx file would reach the game; saves are the game's own");
        if (larger) {
            lt::NeverSave("loading is not hooked");
        }
        return false;
    }
    g_on = true;
    if (!match) { // only kept from the game: BeginLoad refuses ours
        core::diag::Disable(g_feature, "a place does not match");
        if (larger) {
            lt::NeverSave("a place does not match");
        }
        return false;
    }
    // What a load needs before anything writes a file of ours.
    bool reads = Install(kSerialize, &Serialize_detour, g_o.serialize);
    reads = Install(kMissionBegin, &MissionBegin_detour, g_o.missionBegin) && reads;
    reads = PatchCall(kLinkedOpenCall, reinterpret_cast<const void *>(&OpenLinked)) && reads;
    reads = Install(kThrowFile, &ThrowFile_detour, g_o.throwFile) && reads;
    bool ok = PatchLooks(reads);
    g_saves = Install(kSaveGame, &SaveGame_detour, g_o.saveGame);
    if (!g_saves) {
        ok = false;
        if (larger) { // a larger city must never reach the game's own writer, which would cut it short
            lt::NeverSave("the save hook could not be installed");
        }
    }
    ok = PatchCall(kRemoveFolderCall, reinterpret_cast<const void *>(&RemoveFolder_also_ours), 6) && ok;
    ok = Install(kCampaignMenu, &CampaignMenu_detour, g_o.campaignMenu) && ok;
    rp::SetFailForTest(rp::FailFromEnvironment());
    if (rp::FailFromEnvironment() != rp::Step::None) {
        core_log("larger saves: IMPRESSIONS_SAVE_FAIL: every .svx write fails at step %s",
                 rp::StepName(rp::FailFromEnvironment()));
    }
    core_log("larger saves: %s (%s%s)",
             ok ? "every save is written as .svx and read back" : "a hook or patch could not be installed",
             larger ? "the larger tables" : "the game's own counts", writable ? "" : "; no game is saved in this run");
    return ok;
}

bool On()
{
    return g_on;
}

bool Reading()
{
    return g_on && core::diag::Enabled(g_feature);
}

bool StandIns()
{
    return Reading() && Lists() && g_saves && g_writable && !lt::SavesNothing() && !Multiplayer();
}

bool Lists()
{
    return g_on && g_finds;
}

int Save(const char *path, DWORD caller, SaveGame_fn game)
{
    int r = 1;
    const bool linked = path && caller == kLinkedSave;
    if (!g_writable || lt::SavesNothing()) {
        core_log("larger tables: \"%s\" was not saved: a hook the larger tables need is missing in this run",
                 path ? path : "");
        if (!linked) {
            notice::Post(notice::kGameNotSaved, true);
        }
    }
    else if (!path || Multiplayer()) {
        r = GameWay(path, game, "a multiplayer game", &notice::kCityTooLargeToSave);
    }
    else if (!core::diag::Enabled(g_feature)) {
        // The reason to tell is the fault, not the city's size: started again, the game saves this city.
        r = linked ? GameLinked(path, game)
                   : GameWay(path, game, "our writer is off after a fault; a file of ours of that name stays",
                             &notice::kGameNotSaved);
    }
    else {
        r = Write(path, caller, game);
    }
    if (linked) {
        // Without a later mission what is there stays: this one, played again, starts with it.
        const bool later = r != 0 && LaterMissionUses();
        if (r == 0 || later) {
            ForgetOldCity(path);
        }
        if (later) {
            KeepFromOldCity(path);
        }
        if (r != 0) {
            g_cityNotKept = later;
            // Won again in this run, the city would not be kept either (or only a small one).
            g_cityNeedsRestart = !g_writable || lt::SavesNothing() || !core::diag::Enabled(g_feature);
            core_log("larger saves: %s", !later               ? "no later mission goes on with this city: nothing said, and "
                                                                "what is there under its name stays"
                                         : g_cityNeedsRestart ? "a later mission goes on with this city: the player is told, "
                                                                "to start the game again too"
                                                              : "a later mission goes on with this city: the player is told");
        }
    }
    g_lastFailed = r != 0;
    return r;
}

bool LastSaveFailed()
{
    return g_lastFailed;
}

const char *BeginLoad(const char *path)
{
    g_holding = std::exchange(g_holdNext, false); // also what a read that ended in an error left
    if (!g_on || !path) {
        return path;
    }
    const std::string chosen = std::move(g_chosen); // for this load only, whatever comes of it
    g_chosen.clear();
    if (!Choose(path, chosen, kSaveNames, "the city is as it was", &g_loadPath)) {
        g_holding = false;
        return nullptr;
    }
    if (g_pending.active) {
        return g_loadPath.c_str();
    }
    // The game's own save, as it is or as a copy.
    LoadArgs a;
    a.path = g_pending.copy ? g_pending.path : g_loadPath;
    if (!g_pending.copy &&
        g_held.Open(g_loadPath, !game_load::SharesSaves(), &a.why) == rp::Held::State::InUse) {
        a.refusal = Refusal::InUse;
    }
    else {
        a.refusal = CheckGames(g_loadPath, &a.why);
    }
    if (a.refusal == Refusal::None) {
        return g_loadPath.c_str();
    }
    g_held.Close();
    if (g_pending.copy) {
        DeleteFileA(g_pending.part.c_str());
        g_pending = Pending{};
    }
    Refused(a, "the city is as it was");
    g_holding = false;
    return nullptr;
}

void LetGo()
{
    g_held.Close();
}

void EndLoad(int r)
{
    g_held.Close();
    const bool ours = g_pending.active; // Finish tells of one of ours
    const std::string path = g_pending.copy ? g_pending.path : g_loadPath;
    Finish(r != 0 ? "it could not open its save" : "it returned without reading the city", r == 0);
    if (g_on && r != 0 && !ours && rp::Exists(path)) {
        core_log("larger saves: \"%s\": the game could not open it, and has emptied the city already", path.c_str());
        TellRefusal(path, notice::kSaveInUse, true);
    }
    g_holding = false;
}

bool ReadSave(const std::string &path, Blocks *out)
{
    if (!rp::Exists(path)) {
        return false;
    }
    LoadArgs a;
    a.path = path;
    size_t end = 0;
    if (MayBeOurs(path)) {
        out->ours = true;
        if (CheckOurs(&a) == Refusal::None && !Reading()) {
            Refuse(&a, Refusal::Restart, "reading our files is off in this run");
        }
        // Refused before that (the larger limits are off): whose it is, all the same.
        std::string why;
        for (const svx::SectionView &s : a.file.sections) {
            if (a.stream.empty() && s.kind == svx::Kind::Blocks && s.packing == svx::Packing::Raw &&
                !save_preview::Unpack(s.data, s.size, &a.stream, &why)) {
                a.stream.clear();
            }
        }
    }
    else if (!rp::ReadAll(path, kMostFile, &a.data, &a.why)) {
        a.refusal = Refusal::InUse;
    }
    else if (!ContainerEnd(a.data.data(), a.data.size(), &end, &a.why) ||
             !save_preview::Unpack(a.data.data(), a.data.size(), &a.stream, &a.why)) {
        a.refusal = Refusal::Damaged;
        a.stream.clear();
    }
    out->otherVersion = a.refusal == Refusal::None && a.stream.size() >= 2 && (a.stream[0] | a.stream[1] << 8) != kVersion;
    if (!out->otherVersion) {
        TakeMission(a.stream, out);
    }
    if (a.refusal == Refusal::None && out->mission.empty() && !out->otherVersion) {
        Refuse(&a, Refusal::Damaged, "no mission's record in it");
    }
    if (a.refusal != Refusal::None) {
        out->refusal = &RefusalText(a.refusal);
        core_log("larger saves: \"%s\" is not readable (only looked at): %s", path.c_str(), a.why.c_str());
    }
    out->bytes = std::move(a.data);
    return true;
}

bool ReadKeptCity(const std::string &path, Blocks *out)
{
    std::string use = files::Pick(path, "", kLinkedNames);
    if (IsOldCity(path)) { // only one written after that city could not be kept counts (KeepFromOldCity)
        const std::string mark = OldMark(path), ours = files::OursName(path, kLinkedNames);
        const bool game = WrittenAfter(path, mark), our = WrittenAfter(ours, mark);
        if (!game && !our) {
            return false;
        }
        use = game && our ? use : our ? ours : path;
    }
    return ReadSave(use, out);
}

void HoldRefusal()
{
    g_holdNext = true;
    g_refused = false;
    g_refusal = RefusedSave{};
}

bool TakeRefusal(RefusedSave *out)
{
    g_holdNext = false;
    if (!g_refused) {
        return false;
    }
    g_refused = false;
    *out = std::exchange(g_refusal, RefusedSave{});
    return true;
}

bool TakeNoCity(RefusedSave *out)
{
    if (!g_noCity.atBriefing) {
        return false;
    }
    *out = std::exchange(g_noCity, NoCity{}).refused;
    return true;
}

bool TakeCityNotKept(bool *restart)
{
    if (restart) {
        *restart = g_cityNeedsRestart;
    }
    return std::exchange(g_cityNotKept, false);
}

void ChooseFile(const std::string &path)
{
    g_chosen = path;
}

void Classify(const std::string &path, core::options::save_files::Entry *e)
{
    std::vector<unsigned char> start;
    svx::File f;
    std::string why;
    svx::Check c = svx::Check::Damaged;
    const bool opened = rp::ReadStart(path, 256 * 1024, &start);
    if (opened) {
        c = svx::ParseHeader(start.data(), start.size(), e->size, kMark, &f, &why);
    }
    const lt::Lengths most = lt::Most(g_larger);
    Refusal r = Refusal::None;
    if (!opened) {
        r = Refusal::InUse;
    }
    else if (c == svx::Check::Newer) {
        r = Refusal::Newer;
    }
    else if (c != svx::Check::Ok) {
        r = Refusal::Damaged;
    }
    // Our reader off after a fault is not said here: a load says it, and the window would not let the player save under
    // the name of a file it lists as unreadable, which the game's own save can.
    else if (!g_larger && (f.header.flags & svx::kStaysLarge)) {
        r = Refusal::LimitsOff;
    }
    else if (f.header.highest[0] >= static_cast<uint32_t>(most.buildings) ||
             f.header.highest[1] >= static_cast<uint32_t>(most.figures) ||
             f.header.highest[2] >= lt::kRouteFigures.Count()) {
        r = g_larger ? Refusal::Newer : Refusal::LimitsOff;
    }
    e->note = r == Refusal::None ? "" : Tr(RefusalText(r)); // one that can be read needs no line
    e->openable = e->openable && r == Refusal::None;
}

sh::Exportable ExportCheck(const std::string &path)
{
    std::vector<unsigned char> file;
    files::GameSave save;
    std::string why;
    sh::Exportable r = sh::Exportable::Damaged;
    if (rp::ReadAll(path, kMostFile, &file, &why)) {
        r = Inside(file, &save, &why);
    }
    if (r != sh::Exportable::Yes) {
        core_log("larger saves: \"%s\" cannot be exported: %s", path.c_str(), why.c_str());
    }
    return r;
}

bool ExportBytes(const std::string &path, std::vector<unsigned char> *out, std::string *why)
{
    std::vector<unsigned char> file;
    files::GameSave save;
    if (!rp::ReadAll(path, kMostFile, &file, why) || Inside(file, &save, why) != sh::Exportable::Yes ||
        !ListsAsTheGames(path, save, why)) {
        return false;
    }
    out->assign(save.data, save.data + save.size);
    return true;
}

bool ExportCheckRun(ExportFile_fn exportFile, bool first, ExportRun *out, char *why, int size)
{
    *out = ExportRun{};
    if (!Reading() || !g_writable || Multiplayer()) {
        std::snprintf(why, static_cast<size_t>(size), "our writer is not in use");
        return false;
    }
    const std::string stem = WithSlash(Function<Text_fn>(kSaveDir)()) + "export_check";
    const std::string sav = stem + ".sav", ours = stem + ".svx", before = stem + "_first.sav", after = stem + "_game.sav";
    auto clear = [&] {
        for (const std::string &f : {sav, ours, before, after}) {
            DeleteFileA(f.c_str());
        }
    };
    clear();
    std::string reason;
    std::vector<unsigned char> bytesBefore, exported, bytesAfter;
    if (first && !SavedByTheGame(before, &bytesBefore, &reason)) {
        std::snprintf(why, static_cast<size_t>(size), "before the export: %s", reason.c_str());
        clear();
        return false;
    }
    // A save of the city now, as any of the game's callers makes it (through our writer: a .svx).
    const int wrote = Function<SaveGame_fn>(kSaveGame)(sav.c_str());
    if (wrote != 0 || !rp::Exists(ours) || rp::Exists(sav)) {
        std::snprintf(why, static_cast<size_t>(size), "the .svx was not written (%d)", wrote);
        clear();
        return false;
    }
    const sh::Exportable can = ExportCheck(ours);
    const bool written = can == sh::Exportable::Yes && exportFile(ours, sav, &reason) &&
                         rp::ReadAll(sav, kMostFile, &exported, &reason);
    std::string reasonAfter;
    const bool read = SavedByTheGame(after, &bytesAfter, &reasonAfter);
    if (!written || !read) {
        core_log("save export check: \"%s\": FAILED (can be exported: %d; %s; %s)", ours.c_str(), static_cast<int>(can),
                 reason.c_str(), reasonAfter.c_str());
        clear();
        return true;
    }
    out->compared = true;
    out->same = exported == bytesAfter;
    out->differing = Differing(exported, bytesAfter);
    out->firstDiffering = first ? Differing(bytesBefore, exported) : 0;
    WIN32_FILE_ATTRIBUTE_DATA ta{}, tb{};
    const bool timeSame = GetFileAttributesExA(sav.c_str(), GetFileExInfoStandard, &ta) &&
                          GetFileAttributesExA(ours.c_str(), GetFileExInfoStandard, &tb) &&
                          CompareFileTime(&ta.ftLastWriteTime, &tb.ftLastWriteTime) == 0;
    core_log("save export check: \"%s\": %s (export %lu bytes, the game's own save after it %lu bytes, %lu bytes differ; "
             "CRC32 %08lx and %08lx); the export's time %s the .svx's; the game's save before it: %s, %lu bytes differ",
             ours.c_str(), out->same ? "SAME" : "DIFFERENT", static_cast<unsigned long>(exported.size()),
             static_cast<unsigned long>(bytesAfter.size()), static_cast<unsigned long>(out->differing),
             static_cast<unsigned long>(svx::Crc32(exported.data(), exported.size())),
             static_cast<unsigned long>(svx::Crc32(bytesAfter.data(), bytesAfter.size())), timeSame ? "is" : "is NOT",
             first ? "made" : "left out", static_cast<unsigned long>(out->firstDiffering));
    if (!out->same) { // kept for a look at what differs
        CopyFileA(sav.c_str(), (stem + "_export_kept.sav").c_str(), FALSE);
        CopyFileA(after.c_str(), (stem + "_game_kept.sav").c_str(), FALSE);
    }
    clear();
    return true;
}

const Detour *Detours(int *count)
{
    static const Detour kDetours[] = {
        {&kSaveGame, reinterpret_cast<void *>(&SaveGame_detour)},
        {&kSerialize, reinterpret_cast<void *>(&Serialize_detour)},
        {&kThrowFile, reinterpret_cast<void *>(&ThrowFile_detour)},
        {&kMissionBegin, reinterpret_cast<void *>(&MissionBegin_detour)},
        {&kCampaignMenu, reinterpret_cast<void *>(&CampaignMenu_detour)},
    };
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

const Site *const *SitesForTest(int *count)
{
    *count = static_cast<int>(sizeof(kSites) / sizeof(kSites[0]));
    return kSites;
}

void SaveHookMissingForTest()
{
    g_saves = false;
}

void SetForTest(bool on, bool larger, bool writable)
{
    g_on = g_finds = g_saves = on;
    g_oldCities.clear();
    g_noCity = NoCity{};
    g_cityNotKept = false;
    g_larger = larger;
    g_writable = writable;
    g_feature.off = false;
    g_checkFeature.off = false;
    g_repairFeature.off = false;
    g_lastFailed = false;
    g_chosen.clear();
}

void SetWalkForTest(save_preview::Walk_fn walk)
{
    g_walk = walk ? walk : &save_walk::Walk;
}

void ForgetForTest()
{
    g_o = Originals{};
    g_pending = Pending{};
}

void SetOriginalsForTest(const Originals &o)
{
    g_o = o;
}

void SetCheckFaultForTest(bool fault)
{
    g_checkFaultForTest = fault;
}

bool GameSaveUnpacks(const std::vector<unsigned char> &file, std::string *why)
{
    return GameReads(file, why);
}

void ReadingOffForTest()
{
    core::diag::Disable(g_feature, "an offline test");
}

int MissionBeginForTest(DWORD caller)
{
    return MissionBegin(caller);
}

int __fastcall OpenLinkedForTest(void *file, void *, const char *path, DWORD mode, void *exception)
{
    return OpenLinked(file, nullptr, path, mode, exception);
}

BOOL __stdcall RemoveFolderForTest(const char *folder)
{
    return RemoveFolder_also_ours(folder);
}

bool StartTakesForTest(const char *path)
{
    char extension[_MAX_EXT] = "";
    if (!Start_exists(path)) {
        return false;
    }
    _splitpath(path, nullptr, nullptr, nullptr, extension);
    return Start_extension(extension, kSaveNames.game) == 0;
}

} // namespace emperor::save_svx
