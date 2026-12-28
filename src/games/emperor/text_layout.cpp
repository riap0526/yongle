// See text_layout.h.
#include "games/emperor/text_layout.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/font_set.h"
#include "core/lang/date_order.h"
#include "core/lang/font_text.h"
#include "core/log.h"
#include "core/options/save_host.h"
#include "games/emperor/site.h"

#include <algorithm>
#include <cstdio>

// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e), all by disassembly.
//
// The rows a letter covers, from the y its text is drawn at, edge included (first row .. the one after the last): the
// fonts of the windows (0x1e14, 0x1e15, 0x1e18, 0x1e19) in a language's 14 px font -2..12, in the side panel's 12 px font
// -1..11; the small fonts (0x1e16, 0x1e17, 0x1e1a, 0x1e1b) in 12 px -3..9; the titles (0x1e1c, 0x1e1d) in 20 px -2..17. The
// game's capitals: -3..9, a title's -2..16.
//
// A button's frame 0x5bf360 is 3 rows high above and below, and is drawn over the text: for a text of the windows' fonts it
// may start at the text's y - 5 at the lowest and end at its y + 15 at the highest. An object of a list takes its frame's
// left and upper edge, its width and its height (0x5c11a0). A line 0x5bf250 is 3 rows high.
//
// The side panel: who draws a part of it, all without arguments on the stack; those with an object take it in ecx.
// Every call and jump to them is here but the frame of the map of China's (0x5b81d0, hooked by games/emperor/china_map), and
// nothing points to them. They call functions that the windows use too (a company's data 0x54a710, the objects' texts
// 0x5c0fb0), so where a text is drawn from does not say whether it is on the side panel.
namespace emperor::text_layout {
namespace {

using core::layout::Byte;
using core::layout::Jump;
using core::layout::Row;
using core::layout::Short;
using core::layout::Table;
using core::layout::Window;

template <DWORD address> void __cdecl OnSide()
{
    const core::lang::font_text::OnSide side;
    reinterpret_cast<void(__cdecl *)()>(address)();
}
template <DWORD address> void __fastcall ObjectOnSide(void *object, void *)
{
    const core::lang::font_text::OnSide side;
    reinterpret_cast<void(__fastcall *)(void *, void *)>(address)(object, nullptr);
}
template <typename F> const void *To(F *function)
{
    return reinterpret_cast<const void *>(function);
}

constexpr DWORD kContent = 0x53b460;       // the city's
constexpr DWORD kCompany = 0x54b530;       // a company's
constexpr DWORD kCompanyNote = 0x54af50;   // its explanation
constexpr DWORD kHeroNote = 0x515c30;      // a hero's name and explanation
constexpr DWORD kMapContent = 0x5b8660;    // the map of China's
const Row kSidePanelRows[] = {
    Jump(0x5b6280, {0xe8, 0xdb, 0x51, 0xf8, 0xff}, To(&OnSide<kContent>)),
    Jump(0x5b62a1, {0xe8, 0xba, 0x51, 0xf8, 0xff}, To(&OnSide<kContent>)),
    Jump(0x5b62c0, {0xe9, 0x9b, 0x51, 0xf8, 0xff}, To(&OnSide<kContent>)),
    Jump(0x50b68d, {0xe9, 0xce, 0xfd, 0x02, 0x00}, To(&OnSide<kContent>)),
    Jump(0x50b63d, {0xe8, 0xee, 0xfe, 0x03, 0x00}, To(&ObjectOnSide<kCompany>)),
    Jump(0x5b628c, {0xe9, 0x9f, 0x52, 0xf9, 0xff}, To(&ObjectOnSide<kCompany>)),
    Jump(0x50b631, {0xe8, 0x1a, 0xf9, 0x03, 0x00}, To(&ObjectOnSide<kCompanyNote>)),
    Jump(0x5b5ab8, {0xe8, 0x93, 0x54, 0xf9, 0xff}, To(&ObjectOnSide<kCompanyNote>)),
    Jump(0x50b601, {0xe9, 0x4a, 0xf9, 0x03, 0x00}, To(&ObjectOnSide<kCompanyNote>)),
    Jump(0x50b650, {0xe8, 0xdb, 0xa5, 0x00, 0x00}, To(&ObjectOnSide<kHeroNote>)),
    Jump(0x5b5af2, {0xe8, 0x39, 0x01, 0xf6, 0xff}, To(&ObjectOnSide<kHeroNote>)),
    Jump(0x5b81c5, {0xe9, 0x96, 0x04, 0x00, 0x00}, To(&OnSide<kMapContent>)),
};
// The side panel's religion: a value a row further from its title, twice a row given back; the name of the hero in a
// frame a row higher.
const Row kSideReligionRows[] = {
    Byte(0x5a8ec5, {0x6a, 0x12}, 19), Byte(0x5a8f99, {0x83, 0xc6, 0x0c}, 13), Byte(0x5a8ff4, {0x83, 0xc6, 0x0c}, 13),
    Byte(0x5a904c, {0x83, 0xc6, 0x0c}, 13), Byte(0x5a90a4, {0x83, 0xc6, 0x0c}, 13),
    Byte(0x5a90d4, {0x83, 0xc6, 0x0f}, 13), Byte(0x5a90f9, {0x83, 0xc6, 0x0c}, 13), Byte(0x5a9284, {0x6a, 0x12}, 19),
    Byte(0x5a92ef, {0x8d, 0x56, 0x10}, 13), Byte(0x5a9334, {0x6a, 0x12}, 19),
};
// The side panel's administration: its three sentences, centered in x + 70 .. x + 230, but the panel's frame ends at
// x + 217. The words of an English sentence seldom fill a line; a language that breaks its lines anywhere does. Twelve
// letters of 12 px still fit. The two sums below them, in x + 80 .. x + 240, go to the same place.
const Row kSideAdministrationRows[] = {
    Short(0x409a0f, {0x68, 0xa0, 0x00}, 146), Short(0x409a79, {0x68, 0xa0, 0x00}, 146),
    Short(0x409aee, {0x68, 0xa0, 0x00}, 146),
    Short(0x409b75, {0x68, 0xa0, 0x00}, 146), Byte(0x409b7a, {0x83, 0xc2, 0x50}, 70),
    Short(0x409be7, {0x68, 0xa0, 0x00}, 146), Byte(0x409bf0, {0x83, 0xc1, 0x50}, 70),
};
// The side panel's monuments: a name in two lines.
const Row kSideMonumentsRows[] = {
    Byte(0x411582, {0x83, 0xc6, 0x0e}, 16),
};
// The two buttons of the quality, drawn and clicked by numbers of their own (0x5451e0), as high as a letter with a
// button's frame, and their texts; the text of the switch for the entertainers.
const Row kMarketRows[] = {
    Byte(0x545208, {0x8d, 0x51, 0x1b}, 25), Byte(0x54521b, {0x8d, 0x71, 0x2c}, 45),
    Byte(0x545223, {0x8d, 0x41, 0x2f}, 46), Byte(0x54522b, {0x83, 0xc1, 0x40}, 66),
    Byte(0x545922, {0x83, 0xc0, 0x06}, 5), Byte(0x545d6c, {0x8d, 0x53, 0x1b}, 25),
    Byte(0x545d74, {0x8d, 0x53, 0x2c}, 45), Byte(0x545db1, {0x8d, 0x43, 0x2f}, 46),
    Byte(0x545db4, {0x8d, 0x4b, 0x40}, 66), Byte(0x545f2d, {0x83, 0xc1, 0x12}, 16),
    Byte(0x54608e, {0x8d, 0x44, 0x3b, 0x26}, 37), Byte(0x546258, {0x83, 0xc1, 0x55}, 83),
};
// "No room for more", between two lines.
const Row kMillRows[] = {
    Byte(0x556f48, {0x8d, 0x44, 0x28, 0x26}, 37), Byte(0x556f5a, {0x83, 0xc0, 0xfb}, -4),
};
// The line below the heading; the frame of an order.
const Row kInfoStorageRows[] = {
    Byte(0x5d72c9, {0x6a, 0xf9}, -5), Byte(0x5d7733, {0x8d, 0x47, 0x0a}, 11),
};
// The line below the heading; the frames of the three states.
const Row kInfoTradeRows[] = {
    Byte(0x5df747, {0x6a, 0x14}, 22), Byte(0x5df74b, {0x6a, 0xf9}, -6), Byte(0x5dff37, {0x6a, 0x14}, 22),
    Byte(0x5dff3b, {0x6a, 0xf9}, -6), Byte(0x5e0162, {0x6a, 0x14}, 22), Byte(0x5e0166, {0x6a, 0xf9}, -6),
    Byte(0x5e0996, {0x8d, 0x53, 0x0c}, 13),
};
// Its requests 22 rows apart instead of 23, drawn and clicked (the table at 0x871f08), so that "(more)" stands clear of
// the eighth.
const Row kCitySummaryRows[] = {
    Byte(0x5d9a91, {0x83, 0xc6, 0x17}, 22), Byte(0x5d9a94, {0x83, 0xc5, 0x17}, 22),
    Byte(0x5d9ac5, {0x83, 0xc6, 0xfb}, -2), Short(0x871f0e, {0x17, 0x00}, 22), Short(0x871f26, {0x17, 0x00}, 22),
    Short(0x871f2a, {0x2e, 0x00}, 44), Short(0x871f42, {0x2e, 0x00}, 44), Short(0x871f46, {0x45, 0x00}, 66),
    Short(0x871f5e, {0x45, 0x00}, 66), Short(0x871f62, {0x5c, 0x00}, 88), Short(0x871f7a, {0x5c, 0x00}, 88),
    Short(0x871f7e, {0x73, 0x00}, 110), Short(0x871f96, {0x73, 0x00}, 110), Short(0x871f9a, {0x8a, 0x00}, 132),
    Short(0x871fb2, {0x8a, 0x00}, 132), Short(0x871fb6, {0xa1, 0x00}, 154), Short(0x871fce, {0xa1, 0x00}, 154),
    Short(0x871fd2, {0xb8, 0x00}, 176),
};
// The frame under the mouse.
const Row kTradeCommoditiesRows[] = {
    Byte(0x40cd01, {0x6a, 0x12}, 22), Byte(0x40cd77, {0x6a, 0x12}, 22),
};
const Row kTradeCityPopupRows[] = {
    Byte(0x40941f, {0x6a, 0xfa}, -5), Byte(0x4096be, {0x6a, 0xfa}, -5),
};
const Row kIndustryStatusRows[] = {
    Byte(0x40df38, {0x6a, 0x14}, 22),
};
const Row kStoragePopupRows[] = {
    Byte(0x5dd7a4, {0x6a, 0xf8}, -6),
};
// Its button (entry 43 of the table at 0x81c620), higher; the text stays where it is.
const Row kNames51Rows[] = {
    Byte(0x5b75d3, {0x6a, 0x22}, 36), Short(0x81caba, {0x9e, 0x01}, 412), Short(0x81cabe, {0xb0, 0x01}, 434),
};
// The subtitle and the headings of the columns, away from the line and the panel below them.
const Row kMissionGoalsRows[] = {
    Byte(0x55d9cd, {0x8d, 0x4d, 0x2a}, 40), Byte(0x55db0f, {0x8d, 0x4d, 0x40}, 62),
    Byte(0x55db2e, {0x8d, 0x7d, 0x40}, 62), Byte(0x55dbdd, {0x8d, 0x55, 0x40}, 62),
    Byte(0x55df22, {0x8d, 0x45, 0x2a}, 40), Byte(0x55df6e, {0x8d, 0x45, 0x2a}, 40),
};
// As the goals.
const Row kMissionBriefingRows[] = {
    Byte(0x55f883, {0x8d, 0x53, 0x40}, 62), Byte(0x55fa8e, {0x8d, 0x4b, 0x2a}, 40),
};
// The text of a button; the frames under the mouse.
const Row kMapGiftAmountRows[] = {
    Byte(0x4851a2, {0x83, 0xc3, 0x0a}, 8),
};
const Row kMapGiftListRows[] = {
    Byte(0x48601c, {0x6a, 0xf9}, -5),
};
const Row kMapRequestListRows[] = {
    Byte(0x486d10, {0x6a, 0xf9}, -5),
};
const Row kGoodsPopupRows[] = {
    Byte(0x5eb25d, {0x6a, 0xf9}, -6),
};
// The frames of its buttons, and of a troop under the mouse (small letters).
const Row kEnlistRows[] = {
    Byte(0x5ec200, {0x6a, 0xf9}, -6), Byte(0x5ec28c, {0x6a, 0xf9}, -6), Byte(0x5ec313, {0x6a, 0xf9}, -6),
    Byte(0x5ec525, {0x6a, 0xf9}, -6), Byte(0x5ec5b1, {0x6a, 0xf9}, -6), Byte(0x5ec6e9, {0x6a, 0xf9}, -6),
    Byte(0x5ec76a, {0x6a, 0xf9}, -6), Byte(0x5ec7ee, {0x6a, 0xf9}, -6), Byte(0x5ec872, {0x6a, 0xf9}, -6),
    Byte(0x5ecca2, {0x6a, 0x12}, 20), Byte(0x5ecf02, {0x6a, 0x12}, 20), Byte(0x5ed0e1, {0x6a, 0x12}, 20),
};
// The buttons of these four, higher.
const Row kProverbsRows[] = {
    Byte(0x581aa8, {0x6a, 0x14}, 24), Byte(0x581b60, {0x6a, 0x14}, 24),
};
const Row kVictoryRows[] = {
    Short(0x85924e, {0xc4, 0x01}, 455), Short(0x85926a, {0xc4, 0x01}, 455), Short(0x859286, {0xdd, 0x01}, 480),
    Short(0x8592a2, {0xdd, 0x01}, 480),
};
const Row kGoalsRecapRows[] = {
    Short(0x8595ce, {0xd8, 0x01}, 475),
};
const Row kScoreScreenRows[] = {
    Short(0x8595ee, {0xd8, 0x01}, 475), Short(0x85960a, {0xd8, 0x01}, 475),
};
// A question's buttons share its width: wide enough for theirs also when the question is short.
const Row kQuestionRows[] = {
    Byte(0x5bfa90, {0x8d, 0x70, 0x14}, 0x24),
};
// The text of the button that deletes the opened messages, in the button's middle: it is centered in the window, the
// button (0x857ed8) is 10 further right.
const Row kMessageListRows[] = {
    Short(0x54966d, {0x8d, 0x84, 0x10, 0x74, 0xff}, -130),
};

// ---- dates in the language's order (core/lang/date_order) ----

// lang_text_draw 0x5288e0: text_draw 0x528430 with a text of the text file. 0x535ff0: the same with its place looked up in
// a list. The year, 0x5289a0: style 1 and 2 move the second of its two parts left. lang_get_string 0x5278b0, text_get_width
// 0x527a80. Everybody who calls the year's function is here. The city a message is for is put right of its date by the pen
// (0x50cad9, 0x50d50f), which is the year's width alone by then.
const core::lang::date_order::Game kDates{0x5288e0, 0x535ff0, 0x528430, 0x5289a0, 0x5278b0, 0x527a80, 0x10c73d8, 20, 0, 1,
                                          &core::options::save_host::DateText};
namespace dates = core::lang::date_order;

// The date in the top bar starts 80 left of the side panel (0x5b6846 .. 0x5b688d).
const core::site::Var<int> kSidebarX{0x13f8e0c};
constexpr int kBeforeSidebar = 4;
int __cdecl YearInTopBar(int style, int year, int x, int y, int font, int color)
{
    return dates::YearUpTo(*kSidebarX - kBeforeSidebar, style, year, x, y, font, color);
}

// The date below the right end of the population's history begins 445 from the left of a window 560 wide, which has 12 of
// frame.
const core::site::Var<int> kReportX{0x13f8db4};
constexpr int kReportInside = 548;
int __cdecl YearAtHistoryEnd(int style, int year, int x, int y, int font, int color)
{
    return dates::YearUpTo(*kReportX + kReportInside, style, year, x, y, font, color);
}

// The messages on the side panel, 0x448f40: sprintf 0x765058 with "%s %d %s %s" 0x815ce0: the month, the year without its
// sign, text 0 of group 20 when it was below 0, else text 1, and the subject (at most 200 bytes, 0x449014), into 512 bytes.
constexpr int kMostSubject = 500;
int __cdecl DateAndSubject(char *to, const char *, const char *month, int year, const char *era, const char *subject)
{
    char date[160];
    if (dates::Text(month, dates::Before(era) ? -year : year, date, sizeof(date))) {
        return std::snprintf(to, kMostSubject, "%s %s", date, subject);
    }
    return std::snprintf(to, kMostSubject, "%s %d %s %s", month, year, era, subject);
}

// What stands right of a date in the two lists: 100 right of its beginning in a city's events (0x48431f: text_draw's
// arguments), 128 in the list of messages. A date of 12 px letters with an era of three, a year of five numbers (a campaign's
// first year has 16 bits) and a month of three is 142 wide.
constexpr int kEventsFurther = 48;
int __cdecl EventAfterDate(const char *text, int x, int y, int font, int color, int flag)
{
    return reinterpret_cast<int(__cdecl *)(const char *, int, int, int, int, int)>(0x528430)(text, x + kEventsFurther, y, font,
                                                                                             color, flag);
}

const Row kSideMessageRows[] = {Jump(0x449091, {0xe8, 0xc2, 0xbf, 0x31, 0x00}, To(&DateAndSubject))};
const Row kEventLogDateRows[] = {
    Jump(0x4842cf, {0xe8, 0x0c, 0x46, 0x0a, 0x00}, To(&dates::Month)),
    Jump(0x4842f5, {0xe8, 0xa6, 0x46, 0x0a, 0x00}, To(&dates::Year)),
    Jump(0x48431f, {0xe8, 0x0c, 0x41, 0x0a, 0x00}, To(&EventAfterDate)),
};
const Row kMessageDateRows[] = {
    Jump(0x50c9dd, {0xe8, 0xfe, 0xbe, 0x01, 0x00}, To(&dates::Month)),
    Jump(0x50ca18, {0xe8, 0x83, 0xbf, 0x01, 0x00}, To(&dates::Year)),
};
const Row kPictureMessageDateRows[] = {
    Jump(0x50d475, {0xe8, 0x66, 0xb4, 0x01, 0x00}, To(&dates::Month)),
    Jump(0x50d4b2, {0xe8, 0xe9, 0xb4, 0x01, 0x00}, To(&dates::Year)),
};
const Row kMessageListDateRows[] = {
    Jump(0x54999f, {0xe8, 0x3c, 0xef, 0xfd, 0xff}, To(&dates::Month)),
    Jump(0x5499c9, {0xe8, 0xd2, 0xef, 0xfd, 0xff}, To(&dates::Year)),
    Short(0x5495d4, {0x81, 0xc2, 0xaa, 0x00}, 190), // the heading above the subjects
    Short(0x549a37, {0x81, 0xc1, 0xaa, 0x00}, 190),
};
const Row kTopBarDateRows[] = {
    Jump(0x5b6a88, {0xe8, 0x63, 0xf5, 0xf7, 0xff}, To(&dates::MonthPlaced)),
    Jump(0x5b6ab6, {0xe8, 0xe5, 0x1e, 0xf7, 0xff}, To(&YearInTopBar)),
};
const Row kPopulationDateRows[] = {
    Jump(0x5b7a6e, {0xe8, 0x7d, 0xe5, 0xf7, 0xff}, To(&dates::MonthPlaced)),
    Jump(0x5b7a9c, {0xe8, 0xff, 0x0e, 0xf7, 0xff}, To(&dates::Year)),
    Jump(0x5b7b6a, {0xe8, 0x81, 0xe4, 0xf7, 0xff}, To(&dates::MonthPlaced)),
    Jump(0x5b7b9b, {0xe8, 0x00, 0x0e, 0xf7, 0xff}, To(&YearAtHistoryEnd)),
};
const Row kYearAloneRows[] = {Jump(0x44681c, {0xe8, 0x7f, 0x21, 0x0e, 0x00}, To(&dates::Year))};

// ---- the titles of the messages, in every language ----
//
// city_message_panel_layout 0x50bf10 (screen 5: the help pages, and the messages without a large picture) has the title drawn
// by text_draw_centered_str 0x5282a0 when the message gives it no x of its own (0x50c452), from two places: 0x50c4ae for the
// messages of kind 4, 0x50c4dc for all others. The frame it is centered in begins 8 right of the window's left edge
// (0x50c49f, 0x50c4d6) and is 20 wider than the window (0x50c48f, 0x50c4cf), so its middle is 18 right of the window's. And
// text_get_width counts a letter of the title's font 1 wider and a blank 2 wider (0x527aa6, 0x527aae) than text_draw goes on
// (0x528464, 0x528513), so a title is about half of all that further left: a long one looks right, a short one does not. A
// text in a language's own font is measured as it is drawn. A title that has its own x stays there.
//
// How far text_draw goes on: nothing for a control character, 8 for a blank and for a sign without a letter in the table
// 0x8549ac, the letter's width for the others ('_' has one here). The no-break space 0xa0 has the letter of a in that table,
// but is a blank wherever it is not the text's first character (0x52870d).
//
// Its y is 14 below the window's upper edge (0x50c4d2), but the one the message gives for kind 4: 20 in all the game's own.
// The window's frame has the rows 0 to 8, the field below the title begins at 48. A letter's accent reaches 8 above the y,
// a letter's tail ends 22 below it: at 14 an accent lies on the frame, at 20 both are free, in either kind.
constexpr int kTitleIn = 8, kTitleWider = 20; // the game's frame
constexpr int kTitleBlank = 8, kTitleOver = 1;
constexpr char kNoBreakSpace = '\xa0';

using Width_fn = int(__cdecl *)(const char *text, int font);
using Centered_fn = int(__cdecl *)(const char *text, int x, int y, int width, int font, int color, int flag);
const Width_fn kTextWidth = reinterpret_cast<Width_fn>(0x527a80);
const Centered_fn kCentered = reinterpret_cast<Centered_fn>(0x5282a0);

core::diag::Feature g_titles{"the titles of messages (games/emperor/text_layout)"};

struct Title {
    const char *text;
    int x, width, font;
};

int DrawnWidth(const char *text, int font)
{
    if (core::lang::font_text::Ours(text)) {
        return kTextWidth(text, font);
    }
    int all = 0;
    for (const char *c = text; *c; ++c) {
        if (static_cast<BYTE>(*c) < ' ') {
            continue; // not drawn
        }
        const char one[2] = {*c, 0};
        const bool blank = *c == ' ' || (*c == kNoBreakSpace && c != text);
        const int letter = blank ? 0 : kTextWidth(one, font); // 0: no letter in the font
        all += letter > 0 ? letter - kTitleOver : kTitleBlank;
    }
    return all;
}

// The x that puts the title in the middle of the window. One that is wider than the window stays where the game has it.
void PlaceTitle(void *p)
{
    Title &t = *static_cast<Title *>(p);
    const int window = t.width - kTitleWider, drawn = DrawnWidth(t.text, t.font);
    if (drawn > window) {
        return;
    }
    const int gamesPart = std::max((t.width - kTextWidth(t.text, t.font)) / 2, 0);
    t.x += (window - drawn) / 2 - kTitleIn - gamesPart;
}

void DropTitles();

int __cdecl MessageTitle(const char *text, int x, int y, int width, int font, int color, int flag)
{
    Title t{text, x, width, font};
    if (!core::diag::Enabled(g_titles) || !core::diag::Guarded(g_titles, &PlaceTitle, &t)) {
        t.x = x;
        DropTitles(); // the game's own call is back at once: it has the same place and length
    }
    return kCentered(text, t.x, y, width, font, color, flag);
}

const Row kMessageTitleRows[] = {
    Byte(0x50c4d2, {0x83, 0xc0, 0x0e}, 20),
    Jump(0x50c4ae, {0xe8, 0xed, 0xbd, 0x01, 0x00}, To(&MessageTitle)),
    Jump(0x50c4dc, {0xe8, 0xbf, 0xbd, 0x01, 0x00}, To(&MessageTitle)),
};

template <int N> constexpr Window Of(const char *name, const Row (&rows)[N])
{
    return Window{name, rows, N};
}
const Window kWindows[] = {
    Of("the side panel", kSidePanelRows),
    Of("the religion panel", kSideReligionRows),
    Of("the administration panel", kSideAdministrationRows),
    Of("the monuments panel", kSideMonumentsRows),
    Of("the market window", kMarketRows),
    Of("the mill window", kMillRows),
    Of("the warehouse window", kInfoStorageRows),
    Of("the trading post and quay windows", kInfoTradeRows),
    Of("the city summary", kCitySummaryRows),
    Of("the commodities report", kTradeCommoditiesRows),
    Of("the list of cities to trade with", kTradeCityPopupRows),
    Of("the industry report", kIndustryStatusRows),
    Of("the list of orders", kStoragePopupRows),
    Of("the list of names", kNames51Rows),
    Of("the goals", kMissionGoalsRows),
    Of("the briefing", kMissionBriefingRows),
    Of("the size of a gift", kMapGiftAmountRows),
    Of("the gifts", kMapGiftListRows),
    Of("the requests", kMapRequestListRows),
    Of("the list of goods", kGoodsPopupRows),
    Of("the muster window", kEnlistRows),
    Of("the proverbs", kProverbsRows),
    Of("the victory", kVictoryRows),
    Of("the goals once more", kGoalsRecapRows),
    Of("the score", kScoreScreenRows),
    Of("a question", kQuestionRows),
    Of("the list of messages", kMessageListRows),
    Of("the dates of the messages on the side panel", kSideMessageRows),
    Of("the dates of the events", kEventLogDateRows),
    Of("the date of a message", kMessageDateRows),
    Of("the date of a message with a large picture", kPictureMessageDateRows),
    Of("the dates in the list of messages", kMessageListDateRows),
    Of("the date above the city", kTopBarDateRows),
    Of("the dates of the population report", kPopulationDateRows),
    Of("a year alone", kYearAloneRows),
};
constexpr int kWindowCount = static_cast<int>(sizeof(kWindows) / sizeof(kWindows[0]));
Table g_table(kWindows, kWindowCount);
const Window kWindowsOfAll[] = {
    Of("the titles of messages", kMessageTitleRows),
};
constexpr int kWindowOfAllCount = static_cast<int>(sizeof(kWindowsOfAll) / sizeof(kWindowsOfAll[0]));
Table g_tableOfAll(kWindowsOfAll, kWindowOfAllCount);
bool g_on = false; // as asked for last

void DropTitles()
{
    g_tableOfAll.Drop(0);
}

void Set(bool on)
{
    core::layout::Want everywhere;
    everywhere.values = true;
    g_tableOfAll.Set(everywhere);
    if (!on && !g_on) {
        return;
    }
    dates::Attach(kDates);
    const bool first = on && !g_on;
    g_on = on;
    core::layout::Want want;
    want.values = on;
    g_table.Set(want);
    if (first) {
        core_log("layout: %d places of the game's windows set for the language", g_table.RowsChanged());
    }
}

} // namespace

void Apply()
{
    Set(!core::lang::font_text::WhyNot() && core::lang::cjk::LanguageHasFonts());
}

void ApplyForTest(bool ownFonts)
{
    Set(ownFonts);
}

const Table &TheTable()
{
    return g_table;
}

const Window *Windows(int *count)
{
    *count = kWindowCount;
    return kWindows;
}

const Table &TableOfAll()
{
    return g_tableOfAll;
}

const Window *WindowsOfAll(int *count)
{
    *count = kWindowOfAllCount;
    return kWindowsOfAll;
}

} // namespace emperor::text_layout
