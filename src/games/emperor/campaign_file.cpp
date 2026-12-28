// See campaign_file.h.
#include "games/emperor/campaign_file.h"

#include "core/save/replace.h"
#include "games/emperor/save_preview.h"

#include <cstdint>
#include <cstring>

namespace emperor::campaign_file {
namespace {

namespace rp = core::save::replace;

constexpr std::size_t kMostFile = 256u * 1024 * 1024;
constexpr std::uint32_t kContainer = 0xfedcbaaa, kBlock = 0xabcdefff, kTrailer = 0xaaabcdef;
constexpr int kTrailerWords = 15;
constexpr std::size_t kInFolderAt = 0x12;                        // of the campaign, unpacked
constexpr std::size_t kRecordsFrom = 0x3a0, kRecordsTo = 0x5a4; // the ten records: a different place for each version
constexpr std::size_t kNumberAt = 0xc, kNextAt = 0x54, kOpeningAt = 0x58, kTitleAt = 0x5d;
constexpr int kLastOne = 3; // a record's +0x54

std::uint32_t U32(const unsigned char *p)
{
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

std::string PathOf(const std::string &base, const std::string &name, bool inFolder)
{
    return inFolder ? base + name + "\\" + name + ".pak" : base + name + ".pak";
}

// The end of the container's last block; false: cut short or not one. The game writes the numbers after it into every
// campaign's file (0x43a7c0, both of its callers): without all of them the file is cut short.
bool BlocksEnd(const std::vector<unsigned char> &d, std::size_t *end)
{
    if (d.size() < 4 || U32(d.data()) != kContainer) {
        return false;
    }
    std::size_t pos = 4;
    while (d.size() - pos >= 12 && U32(&d[pos]) == kBlock) {
        const std::uint32_t packed = U32(&d[pos + 4]);
        if (packed > d.size() - pos - 12) {
            return false;
        }
        pos += 12 + packed;
    }
    *end = pos;
    // Their length in bytes is the second of them. It leaves out the last eight bytes of the file, which the game does not
    // look at: one that ends in those counts as whole.
    return d.size() - pos >= 8 && U32(&d[pos]) == kTrailer && U32(&d[pos + 4]) <= d.size() - pos;
}

// Where the ten records stand: the one place where each has its number.
std::size_t Records(const std::vector<unsigned char> &s)
{
    std::size_t found = 0;
    for (std::size_t at = kRecordsFrom; at < kRecordsTo && at + kMissions * kMissionSize <= s.size(); ++at) {
        bool all = true;
        for (int k = 0; k < kMissions && all; ++k) {
            all = U32(&s[at + static_cast<std::size_t>(k) * kMissionSize + kNumberAt]) == static_cast<std::uint32_t>(k + 1);
        }
        if (all) {
            if (found) {
                return 0;
            }
            found = at;
        }
    }
    return found;
}

State Fail(Campaign *c, State state, const char *why)
{
    c->state = state;
    c->why = why;
    return state;
}

State ReadFile(Campaign *c)
{
    std::vector<unsigned char> d, s;
    std::size_t end = 0;
    if (!rp::ReadAll(c->path, kMostFile, &d, &c->why)) {
        return c->state = State::Damaged;
    }
    if (!BlocksEnd(d, &end)) {
        return Fail(c, State::Damaged, "not the game's container, or cut short");
    }
    if (!save_preview::Unpack(d.data(), end, &s, &c->why)) {
        return c->state = State::Damaged;
    }
    const std::size_t at = Records(s);
    if (at == 0 || U32(&d[end + 4]) != kTrailerWords * 4 ||
        U32(&d[end + 4 * (kTrailerWords - 1)]) != kTrailer) {
        return Fail(c, State::Unknown, "not laid out as known");
    }
    if ((s[kInFolderAt] == 1) != c->inFolder) {
        return Fail(c, State::Damaged, c->inFolder ? "it says it is not in a folder of its own"
                                                   : "it says it is in a folder of its own");
    }
    for (int k = 0; k < kMissions; ++k) {
        Mission &m = c->missions[k];
        m = ReadMission(&s[at + static_cast<std::size_t>(k) * kMissionSize]);
        if (c->last < 0 && m.next == kLastOne) {
            c->last = k;
        }
    }
    if (c->last < 0) {
        return Fail(c, State::Unknown, "no last mission");
    }
    for (int k = 0; k <= c->last; ++k) {
        const auto place = [&](int n) { return U32(&d[end + 4 * static_cast<std::size_t>(3 + n)]); };
        // It ends where the next one begins; what stands past the last mission's is left over from another file.
        const std::uint32_t from = place(k), to = k < c->last ? place(k + 1) : static_cast<std::uint32_t>(end);
        c->missions[k].map = c->missions[k].opening == kOwnMap && from > 0 && from < to && to <= end;
    }
    return c->state = State::Ok;
}

} // namespace

Mission ReadMission(const unsigned char *record)
{
    Mission m;
    m.number = static_cast<int>(U32(record + kNumberAt));
    m.next = static_cast<int>(U32(record + kNextAt));
    m.opening = static_cast<int>(U32(record + kOpeningAt));
    const char *title = reinterpret_cast<const char *>(record + kTitleAt);
    m.title.assign(title, strnlen(title, kMissionSize - kTitleAt));
    return m;
}

bool Exists(const std::string &base, const std::string &name)
{
    return !name.empty() && (rp::Exists(PathOf(base, name, true)) || rp::Exists(PathOf(base, name, false)));
}

Campaign Read(const std::string &base, const std::string &name, bool inFolderFirst)
{
    Campaign first;
    if (name.empty()) {
        return first;
    }
    for (const bool inFolder : {inFolderFirst, !inFolderFirst}) {
        Campaign c;
        c.path = PathOf(base, name, inFolder);
        c.inFolder = inFolder;
        if (!rp::Exists(c.path)) {
            continue;
        }
        if (ReadFile(&c) == State::Ok) {
            return c;
        }
        if (first.state == State::Missing) {
            first = c;
        }
    }
    return first;
}

bool SameMissions(const Campaign &c, const unsigned char *records)
{
    for (int k = 0; k < kMissions; ++k) {
        const Mission m = ReadMission(records + static_cast<std::size_t>(k) * kMissionSize), &f = c.missions[k];
        if (m.number != f.number || m.next != f.next || m.opening != f.opening || m.title != f.title) {
            return false;
        }
    }
    return true;
}

int CityOf(const unsigned char *ownMap, const char (*names)[260], const unsigned char *from, int k)
{
    for (int i = 0; i < 20 && k >= 0 && k < kMissions; ++i) {
        if (ownMap[k] && names[k][0]) {
            return k;
        }
        k = from[k];
    }
    return -1;
}

bool Unpacks(const std::string &path, std::string *why)
{
    std::vector<unsigned char> d, s;
    return rp::ReadAll(path, kMostFile, &d, why) && save_preview::Unpack(d.data(), d.size(), &s, why);
}

} // namespace emperor::campaign_file
