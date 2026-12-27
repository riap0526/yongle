// Reading the save window's previews (core/options/save_preview) on a thread of ours, so that holding an arrow key over
// the list does not wait for files: the file selected for a moment is read whole into memory (shared, so a player can
// still delete or replace it meanwhile), handed to the game layer's reader, and its minimap drawn with the game's own
// pictures (core/options/save_minimap_sg3). The game thread asks for the selected file each frame and gets what is
// ready; the last few are kept.
//
// Threads: Attach, Want, Get, Forget: the game thread. The reading thread is started at the first file and never
// waited for (it holds no game state; a DLL being unloaded does not join it). A fault while reading or drawing switches
// the preview off for the rest of the run (logged); the window goes on without it.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/diag/guard.h"
#include "core/options/save_minimap_sg3.h"
#include "core/options/save_preview.h"

namespace core::options::save_preview_loader {

using Read_fn = bool (*)(const unsigned char *data, size_t size, save_preview::Preview *out, std::string *why);

// A file read: its preview and its minimap, the part the window shows with a line around it.
struct Done {
    std::wstring path;
    uint64_t written = 0, size = 0;
    bool ok = false;              // false: no preview (why says, for the log)
    std::string why;
    save_preview::Preview preview;
    std::vector<uint16_t> map;    // mapW x mapH, RGB565, save_minimap::kTransparent outside the map
    int mapW = 0, mapH = 0;
    unsigned ms = 0;              // how long reading and drawing took
    // The game layer's words for it, made on the game thread, once for a language (Get's caller fills them;
    // wordsMade: core::lang::g_changes then, -1 not yet).
    int wordsMade = -1;
    std::string city, level, date, population, funds;
};

enum class State {
    Nothing, // no file asked for, or the preview is off
    Waiting, // asked for, not ready (shown as before: the file's name and time)
    Reading, // still not ready after kSlowMs
    Ready,   // read: Done::ok says whether there is a preview
};

constexpr unsigned kSettleMs = 150; // a file stays selected this long before it is read
constexpr unsigned kSlowMs = 500;   // "Reading..." after this long
constexpr size_t kKept = 8;         // previews kept
constexpr uint16_t kFrameColour = 0x3942; // the line around the minimap (a dark brown, RGB565)

struct Game {
    Game(Read_fn read, save_minimap::Sg3Setup art) : read(read), art(std::move(art)) {}
    Read_fn read;
    save_minimap::Sg3Setup art;
};

// Game layer, once (game thread).
void Attach(Game game);
bool Available(); // attached and not switched off

// The selected file (path "" for none) with its time and size as listed. Waits kSettleMs after a change before the
// file is read; a file kept from before is ready at once.
void Want(const std::wstring &path, uint64_t written, uint64_t size, unsigned nowMs);
// What there is for the file wanted last; done is set when Ready (valid until the next Want or Get).
State Get(unsigned nowMs, std::shared_ptr<Done> *done);

// The feature (for the offline test: switched off by a fault on the reading thread).
core::diag::Feature &Feature();

// The offline test: the reading done on the calling thread at once (no thread, no wait).
void SetSynchronousForTest(bool on);

} // namespace core::options::save_preview_loader
