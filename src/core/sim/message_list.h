// A full message list. The games of this family (Emperor, Zeus) keep at most 1,000 city messages; once the list is
// full, the game's message_slot_take finds no empty record, returns -1, and the game drops the new message whole: no
// record, no window, nothing in the sidebar (requests and tributes included). With [gameplay] message_list_full =
// remove_oldest (the default) the oldest message is removed to make room instead: the game layer hooks
// message_slot_take and calls Take, which calls the game's own function first and, only when it says "full", clears
// one record and calls it again (the game itself then moves the newer records down by one and gives record 0, as when
// it finds an empty record). The list keeps the newest 1,000 messages; nothing is shown to the player; the save's format
// does not change (the same array, the same counts).
//
// Which record (from the oldest, record capacity-1, towards the newest): the first one with a message (kind not 0)
// that is not message_current (the one open or selected: the game's own move would leave message_current on the next
// one), whose sequence number is not in the popup queue (its window is still to come), and whose template's category is
// not the one the game's own "delete read messages" keeps (the tutorial's). None: -1 as the game gives it.
//
// Automatic runs (the unattended smoke test, its traces, comparisons and scans: core/diag/autorun Requested()) always run
// as the original game, whatever the settings file says: their evidence is compared with the original's tick by tick.
// Only a run that asks for it in its environment (IMPRESSIONS_MESSAGE_LIST_FULL=remove_oldest) removes the oldest. The
// state and where it comes from are logged once at Attach and on every change ("<game>: message list full: <value>
// (<why>)"), so a test runner can refuse a run that has it on without asking.
//
// Log: the first message removed (or, with original, dropped) after a game was loaded or started, then one line every
// 100. A fault in our part (the record reads, the two writes) is guarded: the two writes are put back, the feature is
// switched off, the game's -1 is returned (the new message is dropped as in the original) and every later call is the
// game's own. Game thread. Nothing here knows a game's addresses: the game layer gives them in a Layout.
#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/diag/guard.h"

namespace core::sim::message_list {

// Where the game keeps its messages (addresses through core/hook/site's image shift, so the offline tests' copy works).
// Every field is given (the constructor takes them all).
struct Layout {
    const char *log;              // the log lines' prefix, e.g. "zeus"
    core::diag::Feature *feature; // the game layer's (its name says which game); switched off on a fault
    DWORD records;                // the first record
    int capacity;                 // records in the array (1,000)
    int stride;                   // bytes per record
    int kindOffset;               // short: the template (0: an empty record)
    int sequenceOffset;           // short: the record's sequence number (what the popup queue holds)
    int yearOffset;               // short: the year it was posted (for the log)
    int monthOffset;              // byte: the month (for the log)
    DWORD count;                  // int: messages in the list (the game adds 1 after message_slot_take)
    DWORD current;                // int: message_current, the record open or selected (-1: none)
    DWORD sequenceCounter;        // int: the next sequence number (the game adds 1 after each message posted)
    DWORD gameYear;               // short: the game's year now (what a new record gets; for the log)
    DWORD gameMonth;              // byte: the game's month now, 0..11 (for the log)
    DWORD queue;                  // int[queueLength]: the popup queue, sequence numbers (0 or less: empty)
    int queueLength;
    DWORD categories;             // short at categories + kind * categoryStride: the template's category
    int categoryStride;
    int keptCategory;             // the category the game's own "delete read messages" never removes

    constexpr Layout(const char *log_, core::diag::Feature *feature_, DWORD records_, int capacity_, int stride_,
           int kindOffset_, int sequenceOffset_, int yearOffset_, int monthOffset_, DWORD count_, DWORD current_,
           DWORD sequenceCounter_, DWORD gameYear_, DWORD gameMonth_, DWORD queue_, int queueLength_,
           DWORD categories_, int categoryStride_, int keptCategory_)
        : log(log_), feature(feature_), records(records_), capacity(capacity_), stride(stride_),
          kindOffset(kindOffset_), sequenceOffset(sequenceOffset_), yearOffset(yearOffset_), monthOffset(monthOffset_),
          count(count_), current(current_), sequenceCounter(sequenceCounter_), gameYear(gameYear_),
          gameMonth(gameMonth_), queue(queue_), queueLength(queueLength_), categories(categories_),
          categoryStride(categoryStride_), keptCategory(keptCategory_)
    {
    }
};

// The environment variable an automatic run sets to remove the oldest (its value: remove_oldest).
constexpr const wchar_t *kRunVariable = L"IMPRESSIONS_MESSAGE_LIST_FULL";

// From the game layer's register_settings: [gameplay] message_list_full (the same texts in every game).
void RegisterSettings();

// From the game layer's attach, once its hook is in (installed true) or not (false, with why): logs the state and its
// source. Reads whether this is an automatic run and what it asks for.
void Attach(const Layout &l, bool installed, const char *why);

// The game's message_slot_take detour: original is the game's function (no arguments, the record or -1 in eax).
int Take(const Layout &l, int (*original)());

// The record that would be removed now (Take's rule), or -1. Reads only.
int Pick(const Layout &l);

// For the smoke test's action: one log line with the list's count, the sequence counter, the records in use and the
// messages removed and dropped since the game was loaded.
void LogState(const Layout &l);

// What Take does now: true = remove the oldest (the setting, unless an automatic run did not ask for it).
bool RemovesOldest();

// Messages removed to make room, and new messages dropped (original, or nothing could be removed), since the game was
// loaded or started (the offline tests and the smoke action).
long Removed();
long Dropped();

} // namespace core::sim::message_list
