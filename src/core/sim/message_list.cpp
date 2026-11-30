// A full message list (message_list.h). Each rule is explained where it is applied below.
#include "core/sim/message_list.h"

#include "core/diag/autorun.h"
#include "core/hook/site.h"
#include "core/log.h"
#include "core/settings/settings.h"

#include <cstring>
#include <cwchar>

namespace {

namespace ml = core::sim::message_list;

constexpr long kLogEvery = 100;

bool g_setting = true;  // gameplay.message_list_full = remove_oldest
bool g_attached = false;
bool g_automatic = false; // an automatic run (core/diag/autorun Requested())
bool g_asked = false;     // ... whose environment asks for remove_oldest
const ml::Layout *g_layout = nullptr; // for the setting's change line

// Since the game was loaded or started. A load (or a new game) is seen as a sequence counter other than the one the
// last call left: only a message posted moves it, by one.
long g_removed = 0;
long g_dropped = 0;
bool g_seen = false;
int g_expected = 0;

template <typename T> T Field(const ml::Layout &l, int record, int offset)
{
    return *core::site::At<volatile T>(l.records + static_cast<DWORD>(record * l.stride + offset));
}

int ReadInt(DWORD address)
{
    return *core::site::At<volatile int>(address);
}

const char *Why()
{
    if (!g_automatic) {
        return "the setting";
    }
    return g_asked ? "an automatic run that asks for it" : "an automatic run: always original unless the run asks";
}

void LogStateLine(const ml::Layout &l)
{
    core_log("%s: message list full: %s (%s)", l.log, ml::RemovesOldest() ? "remove_oldest" : "original", Why());
}

bool Queued(const ml::Layout &l, int sequence)
{
    if (sequence <= 0) {
        return false; // the queue's empty entries are 0; the game gives up on an entry of 0 or less
    }
    const volatile int *q = core::site::At<volatile int>(l.queue);
    for (int k = 0; k < l.queueLength; ++k) {
        if (q[k] == sequence) {
            return true;
        }
    }
    return false;
}

void NewGameCheck(const ml::Layout &l)
{
    const int counter = ReadInt(l.sequenceCounter);
    if (!g_seen || counter != g_expected) {
        g_removed = 0;
        g_dropped = 0;
        g_seen = true;
    }
}

void Done(const ml::Layout &l, int result, int counterBefore)
{
    (void)l;
    g_expected = result >= 0 ? counterBefore + 1 : counterBefore; // the game adds 1 after a record it was given
}

void NoteDropped(const ml::Layout &l, const char *why)
{
    ++g_dropped;
    if (g_dropped == 1) {
        core_log("%s: message list full: a new message was dropped, as in the original game (%s); one line every %ld "
                 "from now on",
                 l.log, why, kLogEvery);
    }
    else if (g_dropped % kLogEvery == 0) {
        core_log("%s: message list full: %ld new messages dropped since the game was loaded (%s)", l.log, g_dropped,
                 why);
    }
}

struct TakeCall {
    const ml::Layout *l;
    int (*original)();
    int result;
    core::diag::Restore r;
};

void TakeBody(void *p)
{
    TakeCall &c = *static_cast<TakeCall *>(p);
    const ml::Layout &l = *c.l;
    c.result = -1;
    const int k = ml::Pick(l);
    if (k < 0) {
        NoteDropped(l, "no message could be removed: every one is open or waiting for its window");
        return;
    }
    const int year = Field<short>(l, k, l.yearOffset);
    const int month = Field<unsigned char>(l, k, l.monthOffset);
    const int kind = Field<short>(l, k, l.kindOffset);
    const int sequence = Field<short>(l, k, l.sequenceOffset);
    volatile int *count = core::site::At<volatile int>(l.count);
    if (!c.r.Set(core::site::At<volatile short>(l.records + static_cast<DWORD>(k * l.stride + l.kindOffset)),
                 static_cast<short>(0)) ||
        !c.r.Set(count, *count - 1)) {
        c.r.Undo();
        NoteDropped(l, "the record could not be cleared");
        return;
    }
    // From here the game's own function moves the records: what it does is not ours to undo. It finds record k empty,
    // moves records 0..k-1 down by one, clears record 0, moves message_current along and gives 0.
    c.r.Forget();
    c.result = c.original();
    if (c.result < 0) {
        // Not expected (record k is empty now): the list stays one shorter, and the new message is dropped as the
        // game would.
        core_log("%s: message list full: the game found no room after record %d was cleared", l.log, k);
        NoteDropped(l, "no room after a record was cleared");
        return;
    }
    ++g_removed;
    if (g_removed == 1) {
        core_log("%s: message list full: the oldest message was removed to make room (record %d: year %d, month %d, "
                 "kind %d, sequence %d); one line every %ld from now on",
                 l.log, k, year, month, kind, sequence, kLogEvery);
    }
    else if (g_removed % kLogEvery == 0) {
        core_log("%s: message list full: %ld messages removed to make room since the game was loaded", l.log,
                 g_removed);
    }
}

const char *const kChoices[] = {"remove_oldest", "original"};
const char *const kChoiceLabels[] = {"remove_oldest (new messages still appear)", "original (new messages are lost)"};

} // namespace

namespace core::sim::message_list {

void RegisterSettings()
{
    using core::settings::Effect;
    using core::settings::Item;
    using core::settings::Type;
    const int i = core::settings::Register(Item{
        "gameplay", "message_list_full", "Full message list",
        "The game keeps at most 1,000 messages. Once the list is full, the original game drops every new message, so "
        "requests and other news never appear. remove_oldest (default): the oldest message is removed to make room. "
        "original: new messages are dropped, as in the original game. Saved games keep the same format and still load "
        "without {product}.",
        Type::Choice, "remove_oldest", Effect::Live, true, true, 0, 0, 0, nullptr, kChoices, kChoiceLabels, 2});
    core::settings::OnChange(i, [](int, const char *v, bool initial) {
        const bool before = RemovesOldest();
        g_setting = std::strcmp(v, "original") != 0;
        if (!initial && g_attached && g_layout) {
            if (RemovesOldest() != before || g_automatic) {
                LogStateLine(*g_layout);
            }
        }
        return true;
    });
}

void Attach(const Layout &l, bool installed, const char *why)
{
    g_automatic = core::diag::autorun::Requested();
    g_asked = false;
    if (g_automatic) {
        wchar_t v[32];
        const DWORD n = GetEnvironmentVariableW(kRunVariable, v, 32);
        if (n > 0 && n < 32) {
            std::size_t len = std::wcslen(v);
            while (len > 0 && v[len - 1] == L' ') {
                v[--len] = 0; // a test runner may pad its variables with spaces
            }
            g_asked = std::wcscmp(v, L"remove_oldest") == 0;
        }
    }
    g_layout = &l;
    g_attached = installed;
    if (!installed) {
        core_log("%s: message list full: original (not installed: %s)", l.log, why ? why : "unknown");
        return;
    }
    LogStateLine(l);
}

bool RemovesOldest()
{
    return g_setting && (!g_automatic || g_asked);
}

int Pick(const Layout &l)
{
    const int current = ReadInt(l.current);
    for (int k = l.capacity - 1; k >= 0; --k) {
        const short kind = Field<short>(l, k, l.kindOffset);
        if (kind == 0 || k == current) {
            continue;
        }
        if (Queued(l, Field<short>(l, k, l.sequenceOffset))) {
            continue;
        }
        const short category = *core::site::At<volatile short>(l.categories +
                                                               static_cast<DWORD>(kind * l.categoryStride));
        if (category == l.keptCategory) {
            continue;
        }
        return k;
    }
    return -1;
}

int Take(const Layout &l, int (*original)())
{
    if (!core::diag::Enabled(*l.feature)) {
        return original(); // switched off after an error, or the hook's site did not match
    }
    const int counter = ReadInt(l.sequenceCounter);
    NewGameCheck(l);
    int result = original();
    if (result >= 0) {
        Done(l, result, counter);
        return result;
    }
    if (!RemovesOldest()) {
        NoteDropped(l, "message_list_full = original");
        Done(l, -1, counter);
        return -1;
    }
    TakeCall c{&l, original, -1, {}};
    if (!core::diag::Guarded(*l.feature, &TakeBody, &c, &c.r)) {
        core_log("%s: message list full: back to the original game after an error (new messages are dropped when the "
                 "list is full)",
                 l.log);
        Done(l, -1, counter);
        return -1;
    }
    Done(l, c.result, counter);
    return c.result;
}

void LogState(const Layout &l)
{
    int used = 0;
    for (int k = 0; k < l.capacity; ++k) {
        used += Field<short>(l, k, l.kindOffset) != 0;
    }
    core_log("%s: message list: year %d month %d: count %d, records in use %d of %d, sequence counter %d, removed "
             "%ld, dropped %ld since the game was loaded (%s)",
             l.log, *core::site::At<volatile short>(l.gameYear), *core::site::At<volatile unsigned char>(l.gameMonth),
             ReadInt(l.count), used, l.capacity, ReadInt(l.sequenceCounter), g_removed, g_dropped,
             RemovesOldest() ? "remove_oldest" : "original");
}

long Removed()
{
    return g_removed;
}

long Dropped()
{
    return g_dropped;
}

} // namespace core::sim::message_list
