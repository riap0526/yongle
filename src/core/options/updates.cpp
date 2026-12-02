#include "core/options/updates.h"

#include "core/game.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "core/options/setting_rows.h"
#include "core/platform/shell_open.h"
#include "core/settings/settings.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace core::options::updates {
namespace {

namespace mt = core::options::menu_text;

unsigned long Now()
{
    return GetTickCount();
}

bool (*g_open)(const wchar_t *, const char *, void (*)(bool, unsigned), unsigned) = &core::platform::ShellOpen;
unsigned long (*g_clock)() = &Now;

constexpr char kScheme[] = "https://";
constexpr size_t kSchemeLength = sizeof(kScheme) - 1;

bool g_pressed = false;     // once in this opening of the window: pressedAt is set
unsigned long g_pressedAt = 0;
// The press whose opening failed (0 none): an answer that comes after a newer press or opening says nothing.
std::atomic<unsigned> g_press{0}, g_failedPress{0};

void Done(bool ok, unsigned press)
{
    if (!ok) {
        g_failedPress = press;
    }
}

void Press()
{
    const unsigned long now = g_clock();
    if (g_pressed && now - g_pressedAt < kAgainMs) {
        return;
    }
    g_pressed = true;
    g_pressedAt = now;
    const unsigned press = ++g_press;
    const std::string page = core_game()->latest_page; // ASCII
    if (!g_open(std::wstring(page.begin(), page.end()).c_str(), "open page", &Done, press)) {
        g_failedPress = press;
    }
}

// The line under the button: only after Windows could not open the page. The address without its scheme, to type.
std::string Note()
{
    const unsigned failed = g_failedPress;
    if (failed == 0 || failed != g_press) {
        return "";
    }
    char text[256];
    std::snprintf(text, sizeof(text), mt::kUpdatesFailed, core_game()->latest_page + kSchemeLength);
    return text;
}

} // namespace

void Rows(std::vector<Row> &rows)
{
    const core_game_info *game = core_game();
    if (setting_rows::Dry() || !game->latest_page) {
        return;
    }
    if (std::strncmp(game->latest_page, kScheme, kSchemeLength) != 0) { // only ever a web page, never a file
        core_log("options window: the latest version's page is not an https address; no Updates row");
        return;
    }
    g_pressed = false;
    ++g_press; // what an earlier opening's press still answers is not shown
    setting_rows::Header(rows, mt::kUpdatesTitle);
    char label[96];
    std::snprintf(label, sizeof(label), mt::kUpdatesVersion, game->product, game->version);
    Row r;
    r.kind = Kind::Button;
    r.label = label;
    r.button = mt::kUpdatesButton;
    r.help = core::settings::GameNames(mt::kUpdatesTip);
    r.press = &Press;
    r.note = &Note;
    rows.push_back(std::move(r));
}

void SetForTest(bool (*open)(const wchar_t *, const char *, void (*)(bool, unsigned), unsigned),
                unsigned long (*clock)())
{
    g_open = open ? open : &core::platform::ShellOpen;
    g_clock = clock ? clock : &Now;
}

} // namespace core::options::updates
