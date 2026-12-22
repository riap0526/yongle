// Whether the held figure records are freed when a city is loaded (the game layers' people_room modules): the part
// that knows no game. Both games keep figure records the game itself never frees (state "to be removed", no kind);
// each game layer finds and frees them in its own figure table, and asks here whether to.
//
// On in a game started by hand, unless IMPRESSIONS_PEOPLE_ROOM=original (a play script whose whole run is compared
// with another run sets it, so both are the original game). Automatic runs (core/diag/autorun Requested(): smoke
// tests, traces, comparisons) run as the original game, because their evidence is compared with the original's tick by
// tick, unless the run asks with IMPRESSIONS_PEOPLE_ROOM=reclaim. Trailing spaces are allowed: a test runner pads its
// variables to one length (several hundred characters). Nothing is shown to the player and nothing is in the settings.
#pragma once

namespace core::sim::people_room {

struct Choice {
    bool reclaim;    // free the held records
    const char *why; // for the log line the game layer writes once ("<game>: people room: <state> (<why>)")
};

// automatic: core::diag::autorun::Requested() (a parameter so the offline tests can give both).
Choice Choose(bool automatic);

} // namespace core::sim::people_room
