// Offline test of core/sim/message_list (not the game): a full message list with the oldest message removed to make
// room. Both games' layouts (Zeus: records of 0x3c bytes, Emperor: 0x40), each on memory of its own, with a fake
// message_slot_take and city_message_post written from the games' code (0x5221b0 and 0x521a70 in Zeus.exe 2.1.4.0,
// 0x547500 and 0x546ea0 in Emperor.exe; the fakes use their own constants, not the Layout the rule is given):
//   - a list not full: the game's own record, nothing removed;
//   - full: the oldest record goes; the oldest in the popup queue, or open (message_current), is kept and the next
//     one goes; the tutorial's category is kept; everything kept: -1 and the message dropped as in the original;
//   - original: nothing removed, the drops counted;
//   - an automatic run: original whatever the settings file says, unless its environment asks (padded too);
//   - 2,000 messages posted with windows queued and popped and a message open: the list stays at 1,000, newest first,
//     every queued message still there when its window comes, the open one the same message, the counts right;
//   - a fault (messages_count on a page that cannot be read): the record cleared is put back, the feature is off, the
//     message is dropped as in the original, and later calls are the game's own.
// Writes test_message_list.log.
#include "core/diag/guard.h"
#include "core/hook/site.h"
#include "core/log.h"
#include "core/settings/settings.h"
#include "core/sim/message_list.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <vector>

// The settings registry and the smoke test's state: only what message_list uses.
namespace core::settings {
namespace {
Apply g_apply = nullptr;
}
int Register(const Item &item)
{
    return std::strcmp(item.key, "message_list_full") == 0 && std::strcmp(item.defaultValue, "remove_oldest") == 0
               ? 0
               : -1;
}
void OnChange(int index, Apply apply)
{
    if (index == 0) {
        g_apply = apply;
    }
}
} // namespace core::settings

namespace core::diag::autorun {
bool g_automatic = false;
bool Requested()
{
    return g_automatic;
}
} // namespace core::diag::autorun

namespace {

namespace ml = core::sim::message_list;

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

bool LogContains(const char *text)
{
    FILE *f = std::fopen("test_message_list.log", "rb");
    if (!f) {
        return false;
    }
    static char buf[1 << 20];
    size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = 0;
    return std::strstr(buf, text) != nullptr;
}

void SetSetting(const char *v)
{
    Check(core::settings::g_apply != nullptr, "the setting registered with its change callback");
    if (core::settings::g_apply) {
        core::settings::g_apply(0, v, false);
    }
}

constexpr int kCapacity = 1000;
constexpr int kKind = 225;     // a template of category 2
constexpr int kTutorial = 226; // a template of category 4

// One game's memory: the records, its variables, the popup queue and the templates' categories.
struct Game {
    const char *name;
    int stride; // the record's size in the game's code (rep movsd of 15 or 16 dwords)
    std::vector<unsigned char> records;
    int count = 0, current = -1, counter = 1, posted = 0, lastPosted = 0;
    short year = -1500;
    unsigned char month = 3;
    int queue[20] = {};
    std::vector<unsigned char> categories; // a short every 0x50 bytes
};

Game *g_game = nullptr; // the game the fakes act on

short &Kind(Game &g, int i)
{
    return *reinterpret_cast<short *>(&g.records[i * g.stride + 0xa]);
}
short &Sequence(Game &g, int i)
{
    return *reinterpret_cast<short *>(&g.records[i * g.stride + 0xc]);
}

// message_slot_take as the games have it (0x5221b0 / 0x547500): record 0 empty: 0, nothing moved. Else the first record
// whose kind is 0, k (none: -1); message_current from 0 to k gets one more; records k-1 .. 0 each move one down
// (dwords: the whole record); record 0's kind is cleared; 0.
int __cdecl FakeSlotTake()
{
    Game &g = *g_game;
    if (Kind(g, 0) == 0) {
        return 0;
    }
    int k = 0;
    while (k < kCapacity && Kind(g, k) != 0) {
        ++k;
    }
    if (k >= kCapacity) {
        return -1;
    }
    if (g.current >= 0 && g.current <= k) {
        ++g.current;
    }
    for (int i = k; i > 0; --i) {
        std::memcpy(&g.records[i * g.stride], &g.records[(i - 1) * g.stride], static_cast<size_t>(g.stride));
    }
    Kind(g, 0) = 0;
    return 0;
}

// city_message_post's part around it (0x521aa2..0x521b2b / 0x546ed2..0x546f57): -1 drops the message; else
// messages_count + 1, the record written (year, kind, read 0, month, sequence = the counter), the counter + 1, and when
// the message opens a window later its sequence number goes into the popup queue's first empty entry (20 at most).
bool Post(const ml::Layout &l, int kind, bool popup)
{
    Game &g = *g_game;
    const int slot = ml::Take(l, &FakeSlotTake);
    if (slot == -1) {
        return false;
    }
    ++g.count;
    g.lastPosted = slot;
    unsigned char *r = &g.records[slot * g.stride];
    *reinterpret_cast<short *>(r + 8) = static_cast<short>(-1900 + g.posted / 12);
    *reinterpret_cast<short *>(r + 0xa) = static_cast<short>(kind);
    *reinterpret_cast<short *>(r + 0xc) = static_cast<short>(g.counter);
    r[0xe] = 0;
    r[0xf] = static_cast<unsigned char>(g.posted % 12);
    if (popup) {
        for (int &q : g.queue) {
            if (q == 0) {
                q = g.counter;
                break;
            }
        }
    }
    ++g.counter;
    ++g.posted;
    return true;
}

// city_message_queue_pop (0x521d30): the first queued sequence number, its entry cleared; the record looked up.
// False when the queued message is no longer in the list (the game then returns: the window never comes).
bool Pop(bool *any)
{
    Game &g = *g_game;
    *any = false;
    for (int &q : g.queue) {
        if (q != 0) {
            const int seq = q;
            q = 0;
            *any = true;
            for (int i = 0; i < kCapacity && Kind(g, i) != 0; ++i) {
                if (Sequence(g, i) == seq) {
                    return true;
                }
            }
            return false;
        }
    }
    return true;
}

void Fill(Game &g, int n)
{
    std::memset(g.records.data(), 0, g.records.size());
    std::memset(g.queue, 0, sizeof(g.queue));
    g.count = 0;
    g.current = -1;
    g.counter = 1;
    g.posted = 0;
    for (int i = 0; i < n; ++i) {
        // newest first: record 0 has the highest sequence number
        Kind(g, i) = kKind;
        Sequence(g, i) = static_cast<short>(n - i);
    }
    g.count = n;
    // As a game loaded: a sequence counter no earlier call left (so the counts start again on the next message).
    static int loads = 0;
    g.counter = n + 1 + 7 * ++loads;
}

bool Ordered(Game &g)
{
    for (int i = 0; i + 1 < kCapacity; ++i) {
        if (Kind(g, i) == 0 || Kind(g, i + 1) == 0 || Sequence(g, i) <= Sequence(g, i + 1)) {
            return false;
        }
    }
    return true;
}

int InUse(Game &g)
{
    int n = 0;
    for (int i = 0; i < kCapacity; ++i) {
        n += Kind(g, i) != 0;
    }
    return n;
}

ml::Layout MakeLayout(Game &g, core::diag::Feature *f)
{
    return ml::Layout(g.name, f, reinterpret_cast<DWORD>(g.records.data()), kCapacity, g.stride, 0xa, 0xc, 0x8, 0xf,
                      reinterpret_cast<DWORD>(&g.count), reinterpret_cast<DWORD>(&g.current),
                      reinterpret_cast<DWORD>(&g.counter), reinterpret_cast<DWORD>(&g.year),
                      reinterpret_cast<DWORD>(&g.month), reinterpret_cast<DWORD>(g.queue), 20,
                      reinterpret_cast<DWORD>(g.categories.data()), 0x50, 4);
}

void RunGame(const char *name, int stride)
{
    char what[160];
    Game g;
    g.name = name;
    g.stride = stride;
    g.records.assign(static_cast<size_t>(kCapacity * stride), 0);
    g.categories.assign(0x50 * 240, 0);
    *reinterpret_cast<short *>(&g.categories[kKind * 0x50]) = 2;
    *reinterpret_cast<short *>(&g.categories[kTutorial * 0x50]) = 4;
    g_game = &g;
    core::diag::Feature feature{"full message list (test)"};
    const ml::Layout l = MakeLayout(g, &feature);
    core::diag::autorun::g_automatic = false;
    ml::Attach(l, true, nullptr);
    SetSetting("remove_oldest");
#define SAY(...) (std::snprintf(what, sizeof(what), __VA_ARGS__), what)

    // Not full.
    Fill(g, 10);
    int counter0 = g.counter;
    Check(Post(l, kKind, false) && g.count == 11 && Sequence(g, 0) == counter0 && Sequence(g, 10) == 1 &&
              ml::Removed() == 0 && ml::Dropped() == 0,
          SAY("%s: a list of 10: the game's own record 0, nothing removed", name));

    // Full: the oldest goes.
    Fill(g, kCapacity);
    counter0 = g.counter;
    Check(ml::Pick(l) == 999, SAY("%s: full: the oldest record (999) is the one picked", name));
    Check(Post(l, kKind, false) && g.count == kCapacity && Sequence(g, 0) == counter0 && Sequence(g, 999) == 2 &&
              Ordered(g) && ml::Removed() == 1,
          SAY("%s: full: record 999 removed, the new one first, 1,000 in order", name));

    // The oldest is queued for its window: the next one goes.
    Fill(g, kCapacity);
    g.queue[3] = Sequence(g, 999);
    Check(ml::Pick(l) == 998, SAY("%s: record 999 in the popup queue: 998 picked", name));
    Post(l, kKind, false);
    Check(Sequence(g, 999) == 1 && Sequence(g, 998) == 3 && g.count == kCapacity && Ordered(g),
          SAY("%s: ... record 999 kept, 998 removed", name));

    // The oldest is open.
    Fill(g, kCapacity);
    g.current = 999;
    Check(ml::Pick(l) == 998, SAY("%s: record 999 is message_current: 998 picked", name));
    Post(l, kKind, false);
    Check(g.current == 999 && Sequence(g, 999) == 1 && g.count == kCapacity,
          SAY("%s: ... message_current still on the same message", name));

    // message_current newer than the one removed: the game moves it along with its message.
    Fill(g, kCapacity);
    g.current = 500;
    const short open = Sequence(g, 500);
    Post(l, kKind, false);
    Check(g.current == 501 && Sequence(g, 501) == open,
          SAY("%s: message_current 500 moves to 501 with its message", name));

    // The tutorial's category is kept.
    Fill(g, kCapacity);
    Kind(g, 999) = kTutorial;
    Check(ml::Pick(l) == 998, SAY("%s: record 999 of the kept category: 998 picked", name));

    // Everything kept: -1, dropped.
    Fill(g, kCapacity);
    for (int i = 0; i < kCapacity; ++i) {
        Kind(g, i) = kTutorial;
    }
    counter0 = g.counter;
    Check(!Post(l, kKind, false) && g.count == kCapacity && g.counter == counter0 && ml::Dropped() == 1 &&
              ml::Removed() == 0,
          SAY("%s: every record kept: -1, the message dropped and counted", name));

    // original.
    SetSetting("original");
    Check(!ml::RemovesOldest(), SAY("%s: message_list_full = original", name));
    Fill(g, kCapacity);
    Check(!Post(l, kKind, false) && Sequence(g, 999) == 1 && g.count == kCapacity && ml::Dropped() == 1 &&
              ml::Removed() == 0,
          SAY("%s: original: nothing removed, the message dropped and counted", name));
    SetSetting("remove_oldest");

    // An automatic run: original whatever the settings file says, unless it asks.
    core::diag::autorun::g_automatic = true;
    SetEnvironmentVariableW(ml::kRunVariable, nullptr);
    ml::Attach(l, true, nullptr);
    Check(!ml::RemovesOldest(), SAY("%s: automatic run, settings file remove_oldest: original", name));
    Fill(g, kCapacity);
    Check(!Post(l, kKind, false) && Sequence(g, 999) == 1, SAY("%s: ... and the message is dropped", name));
    SetSetting("remove_oldest");
    Check(!ml::RemovesOldest(), SAY("%s: ... a change to remove_oldest in the window changes nothing", name));
    SetEnvironmentVariableW(ml::kRunVariable, L"on");
    ml::Attach(l, true, nullptr);
    Check(!ml::RemovesOldest(), SAY("%s: ... a variable of another value: original", name));
    SetEnvironmentVariableW(ml::kRunVariable, L"remove_oldest     ");
    ml::Attach(l, true, nullptr);
    Check(ml::RemovesOldest(), SAY("%s: ... the run asks (padded with spaces): remove_oldest", name));
    SetSetting("original");
    Check(!ml::RemovesOldest(), SAY("%s: ... the run asks, the settings file says original: original", name));
    SetSetting("remove_oldest");
    SetEnvironmentVariableW(ml::kRunVariable, L"remove_oldest");
    ml::Attach(l, true, nullptr);
    Check(ml::RemovesOldest(), SAY("%s: ... the run asks: remove_oldest", name));
    core::diag::autorun::g_automatic = false;
    SetEnvironmentVariableW(ml::kRunVariable, nullptr);
    ml::Attach(l, true, nullptr);

    // 2,000 messages from an empty list; every 7th opens a window (queued), every 61st a window comes (popped: a
    // queued message waits about 1,200 messages, so it reaches the bottom of the list); a message open from the 300th
    // on.
    Fill(g, 0);
    counter0 = g.counter;
    bool ok = true, queuedThere = true, openSame = true;
    int popped = 0;
    short openSeq = 0;
    for (int n = 1; n <= 2000; ++n) {
        ok = Post(l, kKind, n % 7 == 0) && ok;
        if (n % 61 == 0) {
            bool any = false;
            queuedThere = Pop(&any) && queuedThere;
            popped += any;
        }
        if (n == 300) {
            g.current = 250;
            openSeq = Sequence(g, 250);
        }
        if (n > 300) {
            openSame = openSame && g.current >= 0 && g.current < kCapacity && Sequence(g, g.current) == openSeq;
        }
        if (n >= kCapacity && (g.count != kCapacity || InUse(g) != kCapacity)) {
            ok = false;
        }
    }
    Check(ok, SAY("%s: 2,000 messages: every one posted, 1,000 in the list from the 1,000th on", name));
    Check(Ordered(g) && Sequence(g, 0) == counter0 + 1999, SAY("%s: ... newest first, the newest is the 2,000th", name));
    Check(queuedThere && popped > 0, SAY("%s: ... every queued message still there when its window came (%d)", name,
                                         popped));
    // The game pops the first entry, so the later ones wait for the rest of the run: each still in the list.
    int waiting = 0, waitingThere = 0, oldest = -1;
    for (int q : g.queue) {
        if (q != 0) {
            ++waiting;
            for (int i = 0; i < kCapacity; ++i) {
                if (Kind(g, i) != 0 && Sequence(g, i) == q) {
                    ++waitingThere;
                    oldest = i > oldest ? i : oldest;
                    break;
                }
            }
        }
    }
    Check(waiting > 0 && waitingThere == waiting && oldest >= 990,
          SAY("%s: ... the %d messages still queued are all in the list, down to record %d", name, waiting, oldest));
    Check(openSame, SAY("%s: ... the open message stays the same message", name));
    Check(ml::Removed() == 1000 && ml::Dropped() == 0,
          SAY("%s: ... 1,000 removed (%ld), none dropped (%ld)", name, ml::Removed(), ml::Dropped()));
    Check(g.counter == counter0 + 2000, SAY("%s: ... the sequence counter 2,000 further (%d)", name, g.counter));

    // A new game (a sequence counter the last call did not leave): the counts start again.
    Fill(g, kCapacity);
    g.counter = 5000;
    Post(l, kKind, false);
    Check(ml::Removed() == 1, SAY("%s: a game loaded: the removed count starts again", name));

    // A fault: messages_count on a page that cannot be read. Record 999's kind is put back, the feature switched off,
    // -1 given; afterwards the game's own function only.
    void *page = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
    core::diag::Feature faulty{"full message list (fault test)"};
    ml::Layout bad = MakeLayout(g, &faulty);
    bad.count = reinterpret_cast<DWORD>(page);
    Fill(g, kCapacity);
    const short kind999 = Kind(g, 999);
    const int r = ml::Take(bad, &FakeSlotTake);
    Check(r == -1 && Kind(g, 999) == kind999 && Sequence(g, 999) == 1 && !core::diag::Enabled(faulty),
          SAY("%s: a fault: record 999 put back, -1, the feature off", name));
    Kind(g, 5) = 0;
    Check(ml::Take(bad, &FakeSlotTake) == 0 && Kind(g, 0) == 0, SAY("%s: ... then the game's own function only", name));
    VirtualFree(page, 0, MEM_RELEASE);

    ml::LogState(l);
#undef SAY
}

} // namespace

int main()
{
    DeleteFileA("test_message_list.log");
    core_log_open(GetModuleHandleW(nullptr), "test_message_list.log");
    core::diag::InstallExceptionLog();
    ml::RegisterSettings();
    RunGame("zeus", 0x3c);
    RunGame("emperor", 0x40);
    Check(LogContains("zeus: message list full: remove_oldest (the setting)"), "log: the state and its source");
    Check(LogContains("message list full: original (an automatic run: always original unless the run asks)"),
          "log: an automatic run's state");
    Check(LogContains("message list full: the oldest message was removed to make room (record 999"),
          "log: the first removal");
    Check(LogContains("messages removed to make room since the game was loaded"), "log: every 100");
    Check(LogContains("full message list (fault test)"), "log: the feature switched off");
    Check(LogContains("back to the original game after an error"), "log: the fallback");
    Check(LogContains("emperor: message list: year -1500 month 3: count 1000, records in use 999 of 1000"),
          "log: the smoke action's line with the game's date");
    std::printf("%s (%d failed)\n", g_failures ? "FAIL" : "PASS", g_failures);
    core_log_close();
    return g_failures ? 1 : 0;
}
