// The save window's preview in Yongle: see save_preview_host.h.
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e): the top panel (top_bar_piece_and_popup 0x5b6480) writes the
// month as text group 25 and the year with 0x5289a0: before the common era the number, then group 20's word 0; else
// group 20's word 1, then the number; the year it passes is the stored one plus 1 when that is 0 or more. Its funds and
// population icons are China_General.sg3's header groups 109 and 110 (pictures 1506 and 1507). The city's name is
// group 21 (city_name_get 0x4451c0).
#include "games/emperor/save_preview_host.h"

#include <windows.h>

#include <string>

#include "core/hook/site.h"
#include "core/lang/convert.h"
#include "core/log.h"
#include "core/options/save_host.h"
#include "games/emperor/options_original.h"
#include "games/emperor/save_preview.h"
#include "games/emperor/save_walk.h"

namespace emperor::save_preview_host {
namespace {

namespace co = core::options;
namespace sh = core::options::save_host;
using emperor::options_original::GameText;

constexpr int kCityGroup = 21, kMonthGroup = 25, kEraGroup = 20;
constexpr int kFundsIconGroup = 109, kPopulationIconGroup = 110;

uint32_t Read32(uint32_t address)
{
    return *core::site::At<DWORD>(address);
}

bool Read(const unsigned char *data, size_t size, co::save_preview::Preview *out, std::string *why)
{
    return emperor::save_preview::Read(data, size, out, why, &emperor::save_walk::Walk);
}

void Words(const co::save_preview::Preview &p, std::string *city, std::string *date, std::string *campaign)
{
    *city = p.cityText >= 0 ? GameText(kCityGroup, p.cityText) : core::lang::FromGame(p.city);
    // The game adds 1 to a year of the common era only (there is no year 0 on its panel).
    *date = sh::DateText(GameText(kMonthGroup, p.month), p.year < 0 ? p.year : p.year + 1, GameText(kEraGroup, 0),
                         GameText(kEraGroup, 1));
    *campaign = core::lang::FromGame(*campaign);
}

} // namespace

void Attach()
{
    if (!sh::Available()) {
        return;
    }
    const std::wstring dir = sh::GameFolder();
    if (dir.empty()) {
        core_log("save window: the game's folder is not known; no previews");
        return;
    }
    sh::AttachPreview(sh::PreviewGame(&Read, emperor::save_preview::MinimapSetup(dir, &Read32), &Words,
                                      L"DATA\\China_General.sg3", kPopulationIconGroup, kFundsIconGroup));
}

void WordsForTest(const co::save_preview::Preview &p, std::string *city, std::string *date, std::string *campaign)
{
    *campaign = p.campaign;
    Words(p, city, date, campaign);
}

} // namespace emperor::save_preview_host
