// See mission_start.h.
#include "core/save/mission_start.h"

#include "core/save/replace.h"
#include "core/save/svx.h"
#include "core/save/svx_files.h"

#include <cstdint>
#include <cstdio>

namespace core::save::mission_start {
namespace {

namespace files = core::save::svx_files;
namespace rp = core::save::replace;

const files::Pair kNames{".sav", files::kSave};
constexpr int kMostOlder = 10; // the autosaves' setting keeps at most 9; one more in case that changes

std::string Older(const std::string &replay, int n)
{
    return files::Stem(replay, kNames) + "-old" + std::to_string(n) + kNames.game;
}

} // namespace

std::vector<std::string> Both(const std::string &game)
{
    const std::string first = files::Pick(game, "", kNames), ours = files::OursName(game, kNames);
    std::vector<std::string> out{first};
    out.push_back(first == game ? ours : game);
    return out;
}

std::string KeptName(const std::string &campaign, const std::string &numbers)
{
    // The checksum of the whole name keeps two campaigns apart whose names differ in other characters only.
    std::string shown;
    for (const char c : campaign) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (plain && shown.size() < 24) {
            shown += c;
        }
    }
    std::string lower = campaign;
    for (char &c : lower) { // the games compare names so
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + 0x20);
        }
    }
    const std::uint32_t sum =
        core::save::svx::Crc32(reinterpret_cast<const unsigned char *>(lower.data()), lower.size());
    char tail[16];
    std::snprintf(tail, sizeof(tail), "_%08lx", static_cast<unsigned long>(sum));
    return "start_" + shown + numbers + tail + files::kLinkedCity;
}

Found Find(const Wanted &w)
{
    Found f;
    // named: the file's name says it is of this mission, or it is the start the game itself would read, so when it
    // cannot be read that is the reason to give.
    const auto look = [&](const std::string &path, bool named) {
        File file;
        if (!w.read(path, &file)) {
            return false;
        }
        const bool known = !file.mission.empty();
        if (known && !w.same(file.mission)) {
            return false;
        }
        if (file.refusal || !known) {
            if ((named || known) && !f.refusal) {
                f.refusal = file.refusal;
            }
            return false;
        }
        f.found = true;
        f.path = path;
        f.file = std::move(file);
        f.refusal = nullptr;
        return true;
    };
    const std::vector<std::string> now = Both(w.folder + w.replay);
    if (look(now[0], true)) {
        f.current = true;
        return f;
    }
    if (look(now[1], false)) {
        return f;
    }
    if (!w.kept.empty() && look(w.folder + w.kept, true)) {
        f.kept = true;
        return f;
    }
    for (int n = 1; n <= kMostOlder; ++n) {
        for (const std::string &path : Both(w.folder + Older(w.replay, n))) {
            if (look(path, false)) {
                return f;
            }
        }
    }
    return f;
}

bool Keep(const std::string &folder, const std::string &name, const File &file, std::string *why)
{
    return rp::Write(folder + name, file.bytes, false, why);
}

} // namespace core::save::mission_start
