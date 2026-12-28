#include "core/ui/notice.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/log.h"
#include "core/options/fit.h"
#include "core/output/sdl_output.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace core::ui::notice {

namespace {

core::diag::Feature g_feature{"notices in the game's boxes (core/ui/notice)"};
std::atomic<bool> g_attached{false};
Game g_game{"notice", Game::Red::kNone, nullptr, nullptr, nullptr};

// Posted texts (any thread), shown at the next frame.
constexpr int kQueue = 4;
constexpr size_t kQueuedBytes = 3 * (kTextSize - 1); // a character of the game's is at most 3 bytes in UTF-8
struct Posted {
    char text[kQueuedBytes + 1];
    char english[kTextSize]; // the start of it: shown when the language of text is no longer in use
    bool red;
    DWORD at; // GetTickCount when posted
};
SRWLOCK g_lock = SRWLOCK_INIT;
Posted g_queue[kQueue];
int g_queued = 0;

std::atomic<int> g_zoom{-1}; // the zoom to show (-1: nothing new)

bool g_waiting = false; // the last frame did not show the boxes (logged once per wait)
int g_shownFrames = kSettleFrames; // frames in a row that show the boxes, up to kSettleFrames

// As much as a box holds; a language's text that is longer ends in "..." (the English is left as it always was).
// A text in the language's own font is still UTF-8 here: cut between two of its characters.
std::string InGameBytes(const std::string &text)
{
    const std::string all = core::lang::ForGame(text.c_str()).Get();
    if (all.size() < kTextSize || !core::options::fit::On()) {
        return all.substr(0, kTextSize - 1);
    }
    return core::options::fit::Dotted(all.substr(0, core::lang::cjk::CutAt(all, kTextSize - 4)));
}

// Its box's text; "": it cannot be shown any more.
std::string BoxText(const Posted &p)
{
    using core::lang::cjk::Kind;
    if (core::lang::cjk::Classify(p.text) != Kind::NeedsFont || core::lang::g_drawnInOwnFont.load()) {
        return InGameBytes(p.text);
    }
    return core::lang::cjk::Classify(p.english) != Kind::NeedsFont ? InGameBytes(p.english) : "";
}

void Flush(void *)
{
    if (!g_game.showsBoxes()) {
        g_shownFrames = 0;
        // The game clears its boxes on this screen: the texts and the zoom wait. Too old ones are dropped.
        const DWORD now = GetTickCount();
        AcquireSRWLockExclusive(&g_lock);
        int kept = 0, dropped = 0;
        for (int k = 0; k < g_queued; ++k) {
            if (now - g_queue[k].at > kHoldMs) {
                ++dropped;
                continue;
            }
            g_queue[kept++] = g_queue[k];
        }
        const bool wait = g_queued > 0 && !g_waiting;
        g_queued = kept;
        ReleaseSRWLockExclusive(&g_lock);
        if (wait) {
            g_waiting = true;
            core_log("%s: the game shows no notice boxes on this screen: our messages wait for the city", g_game.logPrefix);
        }
        if (dropped) {
            core_log("%s: %d message(s) not shown (waited %lu s for the city)", g_game.logPrefix, dropped,
                     kHoldMs / 1000);
        }
        return;
    }
    if (g_shownFrames < kSettleFrames && ++g_shownFrames < kSettleFrames) {
        return;
    }
    g_waiting = false;
    Posted posted[kQueue];
    AcquireSRWLockExclusive(&g_lock);
    const int n = g_queued;
    std::memcpy(posted, g_queue, sizeof(posted));
    g_queued = 0;
    ReleaseSRWLockExclusive(&g_lock);
    for (int k = 0; k < n && core::diag::Enabled(g_feature); ++k) { // SwitchOff from a box stops the rest
        const std::string text = BoxText(posted[k]);
        if (text.empty() && posted[k].text[0]) {
            core_log("%s: a message in the language before is not shown", g_game.logPrefix);
            continue;
        }
        g_game.newBox(text.c_str(), posted[k].red);
    }
    const int zoom = g_zoom.exchange(-1);
    if (zoom >= 0 && core::diag::Enabled(g_feature)) {
        g_game.zoomBox(zoom);
    }
}

} // namespace

void Install(const Game &game)
{
    g_game = game;
    g_attached.store(true);
    core_log("%s: our messages are shown in the game's notice boxes (also with the game's warnings off)%s",
             g_game.logPrefix, g_game.red == Game::Red::kNone ? "; no red font in this game: errors in the plain one" : "");
}

bool Attached()
{
    return g_attached.load();
}

void SetLogPrefix(const char *prefix)
{
    g_game.logPrefix = prefix;
}

void OnFrame()
{
    if (g_attached.load() && core::diag::Enabled(g_feature)) {
        core::diag::Guarded(g_feature, &Flush, nullptr);
    }
}

namespace {

// The output's own line has only the letters of Windows-1252.
const char *OnLine(const char *text, const char *english)
{
    return core::lang::cjk::Classify(text) == core::lang::cjk::Kind::NeedsFont ? english : text;
}

void PostText(const char *all, const char *logged, bool red)
{
    core_log("%s%s: %s", g_game.logPrefix, red ? " (red)" : "", logged);
    if (!g_attached.load() || !core::diag::Enabled(g_feature)) {
        core::output::SetNotice(OnLine(all, logged), 5000);
        return;
    }
    const std::string text(all, core::lang::cjk::CutAt(all, kQueuedBytes)), shown = InGameBytes(text);
    AcquireSRWLockExclusive(&g_lock);
    bool waiting = false;
    for (int k = 0; k < g_queued && !waiting; ++k) {
        waiting = shown == InGameBytes(g_queue[k].text);
        if (waiting) {
            g_queue[k].at = GetTickCount(); // said again: its wait starts again
            g_queue[k].red = g_queue[k].red || red;
        }
    }
    if (!waiting && g_queued < kQueue) {
        std::snprintf(g_queue[g_queued].text, sizeof(g_queue[g_queued].text), "%s", text.c_str());
        std::snprintf(g_queue[g_queued].english, sizeof(g_queue[g_queued].english), "%s", logged);
        g_queue[g_queued].at = GetTickCount();
        g_queue[g_queued++].red = red;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

} // namespace

void Post(const char *text, bool red)
{
    PostText(text, text, red);
}

void Post(const core::lang::Str &text, bool red)
{
    PostText(core::lang::Tr(text), text.english, red);
}

void PostAnywhere(const core::lang::Str &text, const core::lang::Str *then)
{
    if (g_attached.load() && core::diag::Enabled(g_feature) && g_game.showsBoxes()) {
        Post(text, true);
        if (then) {
            Post(*then, true);
        }
        return;
    }
    std::string all = core::lang::Tr(text), english = text.english;
    if (then) {
        all += std::string(" ") + core::lang::Tr(*then);
        english += std::string(" ") + then->english;
    }
    core_log("%s (red): %s", g_game.logPrefix, english.c_str());
    core::output::SetNotice(OnLine(all.c_str(), english.c_str()), 10000);
}

std::string ZoomText(int percent)
{
    return InGameBytes(core::lang::Format(kZoomFormat, percent));
}

void SwitchOff(const char *why)
{
    core::diag::Disable(g_feature, why);
}

void Zoom(int percent)
{
    if (g_attached.load()) {
        g_zoom.store(percent);
    }
}

void ResetForTest()
{
    g_attached.store(false);
    g_game = Game{"notice", Game::Red::kNone, nullptr, nullptr, nullptr};
    g_waiting = false;
    g_shownFrames = kSettleFrames;
    AcquireSRWLockExclusive(&g_lock);
    g_queued = 0;
    ReleaseSRWLockExclusive(&g_lock);
    g_zoom.store(-1);
}

} // namespace core::ui::notice
