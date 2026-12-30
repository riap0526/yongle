// Work split across our own threads while the caller waits (e.g. the city zoom's scaling)
// The game thread is the one that limits the frame rate
// and what it waits for here must be done before it goes on (the game draws its interface over the
// scaled city next), so the work is cut into pieces of rows that the caller and up to kMaxWorkers threads of ours
// take one by one; ForRows returns when every piece is done. The workers are ours for the processor affinity
// (core/platform/affinity: on the processors apart from the game's); with no processor apart (cpu_affinity =
// original on a one-processor install, or a one-core computer) everything runs on the caller, as before. A piece
// that fails on a worker (a hardware exception, core/diag Guarded) switches the workers off for the rest of the run
// (logged) and the whole job is done again on the caller; so does one that takes longer than 2 s, which is waited for
// first: the pieces use the caller's memory, so ForRows never returns, nor lets an exception of the caller's own piece
// out, while a worker still has one. The worst case is a worker that never finishes (another program stopped it): the
// caller stands still for 10 s, once in a run (longer when it gets no processor time itself; and for each worker it has
// to hold about a second at most, or some seconds when that one gets no processor time), then those workers are held where they are and it goes on alone. Nothing here knows a
// game.
#pragma once

#include "core/display/scaled_rect.h"

namespace core::platform::parallel {

constexpr int kMaxWorkers = 3;
constexpr int kRowsPerPiece = 16;

// core::display::ForRows: fn over [0, count) in pieces of kRowsPerPiece rows, on the caller and our workers (the
// workers start at the first call that can use them). One caller at a time (the game thread).
void ForRows(int count, core::display::RowsFn fn, void *ctx);

// How many workers ForRows uses now (0: everything on the caller), for the log.
int Workers();

// For the offline test: at most n workers from now on (0: none); the next call starts what is missing.
void LimitWorkers(int n);

// For the offline test: how long a piece may take before the workers are switched off, and how long it is waited for.
void LimitWaits(unsigned patienceMs, unsigned longestMs);

} // namespace core::platform::parallel
