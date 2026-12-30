// Offline test of games/emperor/player_file: see test_player_file.h.
#include "games/emperor/test_player_file.h"

#include "core/save/replace.h"
#include "games/emperor/player_file.h"

#include <windows.h>

#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace pf = emperor::player_file;
namespace rp = core::save::replace;
constexpr DWORD kAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

int g_calls = 0;
bool g_ended = false; // the game ended with its error
std::string g_path;
void (*g_beforeOpen)() = nullptr;
std::vector<unsigned char> g_record(pf::kRecordSize);
int g_sign = 0; // the game's own variable for the sign

// The game's order: the path of the last save, then the sign, which is before it in the record.
constexpr size_t kSignAt = 0x9ea0, kPathAt = 0x9ea4, kAfterAt = 0x9fa4;
constexpr size_t kPathInFile = 2 + kSignAt;

// The game's functions, as far as the file goes: opened once, the writer's for itself alone, and an error when that fails.
int __fastcall GameWrite(void *record, void *, const char *path)
{
    ++g_calls;
    g_path = path;
    const HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        g_ended = true;
        return 0;
    }
    DWORD done = 0;
    unsigned char *const r = static_cast<unsigned char *>(record);
    std::memcpy(r + kSignAt, &g_sign, 4);
    WriteFile(h, "\x02\0", 2, &done, nullptr);
    WriteFile(h, r, kSignAt, &done, nullptr);
    WriteFile(h, r + kPathAt, kAfterAt - kPathAt, &done, nullptr);
    WriteFile(h, r + kSignAt, 4, &done, nullptr);
    WriteFile(h, r + kAfterAt, pf::kRecordSize - kAfterAt, &done, nullptr);
    CloseHandle(h);
    return 1;
}

int __fastcall GameRead(void *record, void *, const char *path)
{
    ++g_calls;
    g_path = path;
    if (g_beforeOpen) {
        g_beforeOpen();
    }
    const HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        g_ended = true;
        return 0;
    }
    DWORD done = 0;
    SetFilePointer(h, 2, nullptr, FILE_BEGIN);
    unsigned char *const r = static_cast<unsigned char *>(record);
    ReadFile(h, r, kSignAt, &done, nullptr);
    ReadFile(h, r + kPathAt, kAfterAt - kPathAt, &done, nullptr);
    ReadFile(h, r + kSignAt, 4, &done, nullptr);
    ReadFile(h, r + kAfterAt, pf::kRecordSize - kAfterAt, &done, nullptr);
    CloseHandle(h);
    return 1;
}

// Another program that has a file open for so long.
class Other {
public:
    Other(const std::string &path, DWORD share, int ms)
        : h_(CreateFileA(path.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr)), t_([this, ms] {
              for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end && !done_;) {
                  Sleep(10);
              }
              if (Has()) {
                  CloseHandle(h_);
              }
          })
    {
    }
    ~Other()
    {
        done_ = true;
        t_.join();
    }
    bool Has() const { return h_ != INVALID_HANDLE_VALUE; }

private:
    volatile bool done_ = false;
    HANDLE h_;
    std::thread t_;
};

// The record of a player: another byte from place to place, never 0. 0: the empty one.
unsigned char At(unsigned char which, size_t i)
{
    return which ? static_cast<unsigned char>((which * 38 + i * 7 + (i >> 8) * 3) | 1) : 0;
}

int SignOf(unsigned char which)
{
    return 0x01010101 * which;
}

// What the game's writer makes of it.
std::vector<unsigned char> FileOf(unsigned char which)
{
    std::vector<unsigned char> b{2, 0};
    const auto put = [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) {
            b.push_back(At(which, i));
        }
    };
    put(0, kSignAt);
    put(kPathAt, kAfterAt);
    b.insert(b.end(), 4, which);
    put(kAfterAt, pf::kRecordSize);
    return b;
}

std::vector<unsigned char> Get(const std::string &path)
{
    std::vector<unsigned char> b;
    std::string why;
    rp::ReadAll(path, 1 << 20, &b, &why);
    return b;
}

void Put(const std::string &path, const std::vector<unsigned char> &bytes)
{
    const HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD done = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr);
    CloseHandle(h);
}

struct Done {
    DWORD ms;
    int calls;
    bool ended;
};

Done Call(bool write, const std::string &path)
{
    g_calls = 0;
    g_ended = false;
    const DWORD from = GetTickCount();
    if (write) {
        pf::WriteForTest(g_record.data(), path.c_str(), g_sign, &GameWrite);
    }
    else {
        pf::ReadForTest(g_record.data(), path.c_str(), &GameRead);
    }
    return {GetTickCount() - from, g_calls, g_ended};
}

void Record(unsigned char which)
{
    for (size_t i = 0; i < g_record.size(); ++i) {
        g_record[i] = At(which, i);
    }
    g_sign = SignOf(which); // the record gets it when it is written
}

bool Is(unsigned char which)
{
    for (size_t i = 0; i < g_record.size(); ++i) {
        if (g_record[i] != (i >= kSignAt && i < kPathAt ? which : At(which, i))) {
            return false;
        }
    }
    return true;
}

} // namespace

void PlayerFileTests(void (*check)(bool ok, const char *what))
{
    char temp[MAX_PATH];
    GetTempPathA(MAX_PATH, temp);
    const std::string dir = std::string(temp) + "player_file_" + std::to_string(GetCurrentProcessId()) + "\\";
    CreateDirectoryA(dir.c_str(), nullptr);
    static std::string s_eric;
    s_eric = dir + "One.dat";
    const std::string &one = s_eric, two = dir + "Two.dat", three = dir + "Three.dat";
    pf::ResetForTest();
    Done d{};

    // Written.
    Record(1);
    d = Call(true, one);
    check(!d.ended && d.calls == 0 && Get(one) == FileOf(1) && Is(1),
          "player's record: a new one written, byte for byte what the game writes; the sign is the game's of now");
    Record(1);
    GameWrite(g_record.data(), nullptr, three.c_str());
    check(Get(three) == Get(one), "... the same as the model's of the game");
    DeleteFileA(three.c_str());
    Record(2);
    {
        const Other reader(one, kAll, 20000);
        d = Call(true, one);
        check(reader.Has() && !d.ended && d.ms < 900, "player's record: written at once while another program reads it");
    }
    check(Get(one) == FileOf(2), "... and it is the new one");
    Record(3);
    {
        const Other alone(one, 0, 300);
        d = Call(true, one);
        check(alone.Has() && !d.ended && d.ms >= 200 && Get(one) == FileOf(3),
              "player's record: another program has it alone for a moment: waited for, then written");
    }
    Record(4);
    {
        const Other alone(one, 0, 20000);
        d = Call(true, one);
        check(alone.Has() && !d.ended && d.calls == 0 && d.ms >= 900 && d.ms < 5000,
              "player's record: ... alone for long: about a second, then the game goes on");
    }
    check(Get(one) == FileOf(3), "... the file as it was");
    d = Call(true, one);
    check(!d.ended && Get(one) == FileOf(4), "... and the next save writes it");
    Record(5);
    std::vector<unsigned char> longer = FileOf(6);
    longer.resize(longer.size() + 500, 6);
    Put(one, longer);
    d = Call(true, one);
    check(Get(one) == FileOf(5), "player's record: a longer file ends where the new one does");
    Record(7);
    SetFileAttributesA(one.c_str(), FILE_ATTRIBUTE_READONLY);
    d = Call(true, one);
    SetFileAttributesA(one.c_str(), FILE_ATTRIBUTE_NORMAL);
    check(!d.ended && d.ms < 900 && Get(one) == FileOf(5),
          "player's record: a read-only file: not waited for, not written, the game goes on");

    // Read.
    pf::ResetForTest();
    Put(one, FileOf(11));
    Put(two, FileOf(12));
    Record(0);
    d = Call(false, one);
    check(!d.ended && Is(11) && g_path == one, "player's record: read");
    d = Call(false, three);
    check(d.calls == 1 && d.ms < 900 && !rp::Exists(three), "player's record: no such file: the game's own way, not waited for");
    Record(8);
    d = Call(true, three);
    check(Get(three) == FileOf(8), "... and written then: a new player");
    DeleteFileA(three.c_str());
    {
        const Other reader(two, kAll, 20000);
        d = Call(false, two);
        check(reader.Has() && !d.ended && Is(12) && d.ms < 900, "player's record: read at once while another program reads it");
    }
    {
        const Other alone(one, 0, 300);
        d = Call(false, one);
        check(alone.Has() && !d.ended && Is(11) && d.ms >= 200,
              "player's record: another program has it alone for a moment: waited for, then read");
    }
    static HANDLE s_writer;
    s_writer = INVALID_HANDLE_VALUE;
    g_beforeOpen = [] { s_writer = CreateFileA(s_eric.c_str(), GENERIC_WRITE, kAll, nullptr, OPEN_EXISTING, 0, nullptr); };
    d = Call(false, one);
    g_beforeOpen = nullptr;
    check(!d.ended && s_writer == INVALID_HANDLE_VALUE, "player's record: no other program gets it between our look and the game's open");
    {
        const Other writer(one, FILE_SHARE_WRITE, 20000); // it lets nobody read
        d = Call(false, one);
        check(writer.Has() && !d.ended && d.calls == 0 && d.ms >= 900 && d.ms < 5000 && Is(0),
              "player's record: ... alone for long: about a second, then an empty one, not the last player's");
        Record(13);
        d = Call(true, one);
        check(!d.ended && d.calls == 0 && d.ms >= 900 && d.ms < 5000, "... a save then waits about a second, too");
    }
    check(Get(one) == FileOf(11), "... and leaves it as it was");
    Record(0);
    d = Call(true, one);
    check(!d.ended && d.calls == 0 && Get(one) == FileOf(11), "... free again: nothing of the empty record is written");
    Record(13);
    d = Call(true, one);
    std::vector<unsigned char> last = FileOf(11);
    for (size_t i = 0; i < kAfterAt - kPathAt; ++i) {
        last[kPathInFile + i] = At(13, kPathAt + i);
    }
    check(!d.ended && d.calls == 0 && Get(one) == last, "... only the last save, once there is one: the player keeps the rest");
    std::vector<unsigned char> earlier = FileOf(11);
    earlier[0] = 1; // the version
    Put(one, earlier);
    d = Call(true, one);
    check(!d.ended && d.calls == 0 && Get(one) == earlier, "... not into a file of another version");
    Put(one, {1, 0, 7, 7, 7});
    d = Call(true, one);
    check(!d.ended && d.calls == 0 && Get(one) == std::vector<unsigned char>({1, 0, 7, 7, 7}), "... not into a file of another format");
    Put(one, FileOf(11));
    d = Call(true, two);
    check(!d.ended && Get(two) == FileOf(13), "... another player's is written");
    d = Call(false, one);
    check(!d.ended && Is(11), "... chosen again: read");
    Record(14);
    d = Call(true, one);
    check(!d.ended && Get(one) == FileOf(14), "... and written again");
    {
        const Other alone(one, 0, 20000);
        Call(false, one);
    }
    Record(16);
    d = Call(true, dir + "oNE.DAT");
    std::vector<unsigned char> still = FileOf(14);
    for (size_t i = 0; i < kAfterAt - kPathAt; ++i) {
        still[kPathInFile + i] = At(16, kPathAt + i);
    }
    check(!d.ended && Get(one) == still, "player's record: not read, its name typed in other letters: the player keeps the rest");
    Call(false, one);
    // The game takes a file in use for none, and makes a new player of that name.
    Record(17);
    std::memset(g_record.data() + kPathAt, 0, kAfterAt - kPathAt);
    {
        const Other alone(one, 0, 300);
        d = Call(true, one);
        check(alone.Has() && !d.ended && Get(one) == still, "player's record: a new player of a name that is there: the old one stays");
    }
    d = Call(true, three);
    check(!d.ended && Get(three).size() == still.size() && Get(three)[kPathInFile] == 0, "... of another name: written");
    d = Call(true, three);
    g_sign = SignOf(18);
    d = Call(true, three);
    check(!d.ended && Get(three)[2 + kAfterAt - 4] == 18, "... and again before the first save");
    DeleteFileA(three.c_str());
    {
        const Other alone(one, 0, 20000);
        Call(false, one);
    }
    DeleteFileA(one.c_str());
    Record(15);
    d = Call(true, one);
    check(!d.ended && Get(one) == FileOf(15), "player's record: not read, then deleted, a new player of that name: written");

    DeleteFileA(one.c_str());
    DeleteFileA(two.c_str());
    check(RemoveDirectoryA(dir.c_str()) != 0, "player's record: no other file left");
}
