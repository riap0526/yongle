// Offline test of core/settings/not_saved (no game, no DLL): what the player is told when the settings file could not be
// read at start-up or a change could not be saved, with the file's name in it, short enough for the output's line; the
// English when a translation has letters that line cannot show.
#include "core/game.h"
#include "core/lang/strings.h"
#include "core/output/sdl_output.h"
#include "core/settings/not_saved.h"
#include "core/settings/settings.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {
std::string g_now, g_first; // what SetNotice, SetNoticeFromFirstFrame were given
unsigned g_nowMs = 0, g_firstMs = 0;
bool g_unread = false;
void (*g_tell)() = nullptr;
const char *g_translation = nullptr;
int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-88s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += !ok;
}
} // namespace

namespace core::output {
void SetNotice(const char *utf8, unsigned ms)
{
    g_now = utf8;
    g_nowMs = ms;
}
void SetNoticeFromFirstFrame(const char *utf8, unsigned ms)
{
    g_first = utf8;
    g_firstMs = ms;
}
} // namespace core::output

namespace core::settings {
bool Unread()
{
    return g_unread;
}
void SetNotSaved(void (*tell)())
{
    g_tell = tell;
}
} // namespace core::settings

int main()
{
    const std::string ini = core_game()->ini_file_utf8;
    const std::string notRead = ini + " could not be opened. The game is using its default settings, and changes are not saved. "
                                      "Restart the game to try again.";
    const std::string notSaved = "Your changes could not be saved to " + ini + ". They stay active until you close the game.";

    core_settings_notices();
    Check(g_first.empty() && g_now.empty() && g_tell, "the settings were read: nothing is said at start-up");
    g_tell();
    Check(g_now == notSaved && g_nowMs == 10000, "a change was not saved: said for 10 seconds");

    g_now.clear();
    g_unread = true;
    core_settings_notices();
    Check(g_first == notRead && g_firstMs == 20000 && g_now.empty(),
          "the settings could not be read: said from the first picture on, for 20 seconds");
    g_tell();
    Check(g_now == notSaved, "a change in that run: it is in effect, but not saved");
    Check(notRead.size() < 200 && notSaved.size() < 200, "both fit the output's line, also with a longer file name");

    core::lang::g_lookup.store([](const core::lang::Str &) { return g_translation; });
    g_translation = "Non enregistr\xc3\xa9 : {0}";
    g_tell();
    Check(g_now == "Non enregistr\xc3\xa9 : " + ini, "a translation");
    g_translation = "\xe7\x84\xa1\xe6\xb3\x95 {0}";
    g_tell();
    Check(g_now == notSaved, "letters that line does not have: the English");
    core::lang::g_lookup.store(nullptr);

    std::printf("RESULT: %s\n", g_failures ? "FAIL" : "PASS");
    return g_failures ? 1 : 0;
}
