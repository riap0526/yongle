#include "games/emperor/side_info.h"

#include "core/lang/strings.h"
#include "core/log.h"
#include "core/options/menu_text.h"
#include "games/emperor/options_original.h"
#include "games/emperor/site.h"

#include <algorithm>

// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e):
// - Labor: labor_allocate 0x4f1590 writes the unemployed 0x1312204, their percentage 0x1312208 (0x408ba0: 0 when nobody
//   can work) and the workers needed 0x1312210; the side panel's Industry page 0x40d430 shows the same three.
// - The events: the count 0xc7eda0 and the records from 0xc75098, 0x10c bytes each (event list 0xc75090: +8, +0x9d10; the
//   fixed record 140 is not walked). +2 the kind (2: an invasion), +3 the month and +0x14 the year (after the first year
//   0xc5cae0) it leaves, +0x2c the months it travels, +0x28 the flags (0x20001: no event of its own, a template; 4: over or
//   called off), +0x57 the messages already sent (0x4a5340).
// - The months since it left: 0x4a0ce0 (a month of 0 counts as 12, on both sides); left to go: 0x4a0d30, +0x2c less those;
//   under way: 0x4a0c60 (flags, left already, not more months than it travels).
// - The messages that say how many months: +0x57's 1, 4, 8 and 0x40 (2 is the spy's report, which says no number). 0x40 is
//   also sent 6 months ahead for an army that has not left yet (0x4a57a7..0x4a5806). So the number is shown only after
//   the game has said it. One case is left out on purpose: that last message for a template record (the game does not look
//   at the flags there); such an army need not come.
// - The enemy's soldiers in the city: 0x1312564, counted as they come and go (0x4ebb40).
// - The heroes: cReligion 0x1312f08, its four religions at +0x38..+0x44 (the ancestors first: 0x5a7940), each with three
//   heroes from +0x28, 0x18 bytes each (0x5a7010): +0xc the state (0: not in this mission), +0x10 the hero's number,
//   +0x14 the mood (-50..150 for the ancestors, 0..150 for the others). The moods' words: 0x5a93b0, texts 185, 12 on.
namespace emperor::side_info {
namespace {

namespace sr = core::ui::side_rows;
namespace mt = core::options::menu_text;
using core::site::At;

const Var<int> kUnemployed{0x1312204}, kUnemployedPercent{0x1312208}, kWorkersNeeded{0x1312210};
const Var<int> kEnemySoldiers{0x1312564};
const Var<int> kEventCount{0xc7eda0};
constexpr DWORD kEvents = 0xc75098, kEventSize = 0x10c;
constexpr int kMostEvents = 140;
const Var<short> kFirstYear{0xc5cae0};
const Var<int> kYear{0xd623fc}, kMonth{0xc82eec};
constexpr DWORD kReligions = 0x1312f08 + 0x38;

constexpr unsigned kNotAnEvent = 0x20001, kOver = 4;
constexpr unsigned kSaidMonths = 0x4d, kSaidSix = 0x40;
constexpr int kTextHeroes = 185, kTextMoods = 12; // EmperorText.eng: 0 "Nu Wa" ..., 12 "Angry" ... 19 "Exalted"
constexpr int kMoods = 8, kDiscontented = 3;      // the first three moods are below Contented

void Once(bool *said, const char *what, int a, int b)
{
    if (!*said) {
        *said = true;
        core_log("emperor: side extras: not shown: %s (%d, %d)", what, a, b);
    }
}

template <typename T> T Field(const unsigned char *record, int at)
{
    return *reinterpret_cast<const volatile T *>(record + at);
}

int MonthOf(int month)
{
    return month == 0 ? 12 : month;
}

// The months until the nearest army the game has told of (0: none); -1: a number that makes no sense.
int ArmyMonths()
{
    const int count = *kEventCount;
    if (count < 0 || count > kMostEvents) {
        return -1;
    }
    int nearest = 0;
    for (int i = 0; i < count; ++i) {
        const unsigned char *e = At<unsigned char>(kEvents + i * kEventSize);
        if (Field<unsigned char>(e, 2) != 2 || (Field<unsigned>(e, 0x28) & (kNotAnEvent | kOver)) != 0) {
            continue;
        }
        const unsigned said = Field<unsigned char>(e, 0x57);
        const int travels = Field<short>(e, 0x2c);
        const int gone = (*kYear - *kFirstYear - Field<short>(e, 0x14)) * 12 + MonthOf(*kMonth) -
                         MonthOf(Field<unsigned char>(e, 3));
        const int left = travels - gone;
        const bool underWay = gone >= 0 && gone <= travels;
        const bool shown = (said & kSaidMonths) != 0 && underWay;
        const bool sixAhead = (said & kSaidSix) != 0 && gone < 0 && left <= 6;
        if ((!shown && !sixAhead) || left < 1) {
            continue;
        }
        nearest = nearest == 0 ? left : std::min(nearest, left);
    }
    return nearest;
}

int MoodWord(int mood) // 0x5a93b0
{
    constexpr int kFrom[kMoods - 1] = {-40, -20, 0, 21, 41, 61, 81};
    return static_cast<int>(std::count_if(kFrom, kFrom + kMoods - 1, [mood](int from) { return mood >= from; }));
}

// False: something there makes no sense; the block is left out.
bool Heroes(sr::Block *out)
{
    static bool said = false;
    int count[kMoods] = {};
    for (int r = 0; r < 4; ++r) {
        const auto *religion = *At<const unsigned char *>(kReligions + r * 4);
        if (!religion) {
            Once(&said, "the heroes: a religion is missing", r, 0);
            return false;
        }
        for (int k = 0; k < 3; ++k) {
            const unsigned char *hero = religion + 0x28 + k * 0x18;
            const int state = Field<int>(hero, 0xc), number = Field<int>(hero, 0x10), mood = Field<int>(hero, 0x14);
            if (state == 0) {
                continue;
            }
            if (state < 0 || state > 2 || number != r * 3 + k || mood < (r == 0 ? -50 : 0) || mood > 150) {
                Once(&said, "the heroes: a state, number or mood is not one the game uses", number, mood);
                return false;
            }
            const int word = MoodWord(mood);
            ++count[word];
            out->rows.push_back(sr::Row{options_original::GameText(kTextHeroes, number),
                                        options_original::GameText(kTextHeroes, kTextMoods + word), false, word < kDiscontented});
            if (out->rows.back().name.empty() || out->rows.back().value.empty()) {
                Once(&said, "the heroes: no text for a hero or a mood", number, word);
                return false;
            }
        }
    }
    int discontented = 0;
    for (int w = 0; w < kMoods; ++w) {
        if (count[w] > 0) {
            const bool bad = w < kDiscontented;
            out->counted.push_back(
                sr::Row{options_original::GameText(kTextHeroes, kTextMoods + w), std::to_string(count[w]), bad, bad});
            discontented += bad ? count[w] : 0;
        }
    }
    if (discontented > 0) {
        out->upset = sr::Row{core::lang::Tr(mt::kSideHeroes),
                             core::lang::Format(mt::kSideDiscontented, discontented), false, true};
    }
    out->title = core::lang::Tr(mt::kSideHeroes);
    out->englishTitle = mt::kSideHeroes.english;
    return true;
}

} // namespace

void Read(sr::Data *out)
{
    static bool saidLabor = false, saidArmy = false;
    if (!sr::Unemployed(*kUnemployed, *kUnemployedPercent, *kWorkersNeeded, &out->unemployed)) {
        Once(&saidLabor, "the unemployed: not numbers the game uses", *kUnemployed, *kUnemployedPercent);
    }
    const int months = ArmyMonths();
    if (!sr::Army(*kEnemySoldiers, months, &out->army)) {
        Once(&saidArmy, "the enemy's army: not numbers the game uses", *kEnemySoldiers, months);
    }
    sr::Block heroes;
    if (Heroes(&heroes) && !heroes.rows.empty()) {
        out->blocks.push_back(std::move(heroes));
    }
}

} // namespace emperor::side_info
