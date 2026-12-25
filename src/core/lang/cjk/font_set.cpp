// See font_set.h.
#include "core/lang/cjk/font_set.h"

#include "core/diag/guard.h"
#include "core/log.h"

#include <memory>
#include <vector>

namespace core::lang::cjk {
namespace {

constexpr size_t kMaxSetBytes = 64u * 1024 * 1024; // of one language's files

struct Loaded {
    std::string path;
    std::shared_ptr<const FontFile> file;
    std::unique_ptr<Face> faces[kLevels];
};

std::vector<std::unique_ptr<Loaded>> g_loaded; // every font file loaded so far
Face *g_inUse[kLevels] = {};
unsigned g_changes = 0;

Loaded *FindOrRead(const std::string &path, std::string *why)
{
    for (const auto &l : g_loaded) {
        if (l->path == path) {
            return l.get();
        }
    }
    auto l = std::make_unique<Loaded>();
    l->path = path;
    l->file = FontFile::Read(path, why);
    if (!l->file) {
        return nullptr;
    }
    g_loaded.push_back(std::move(l));
    return g_loaded.back().get();
}

} // namespace

Look LevelLook(Level level)
{
    switch (level) {
    case Level::Side:
        return {12, false, false};
    case Level::Normal:
        return {14, false, false};
    case Level::Text:
        return {16, false, false};
    case Level::Title:
        break;
    }
    return {24, true, true};
}

bool UseFonts(const std::string &folder, const FontNames &names)
{
    const std::string *files[kLevels] = {&names.side, &names.normal, &names.text, &names.title};
    Face *faces[kLevels] = {};
    const size_t before = g_loaded.size();
    std::vector<const FontFile *> counted;
    size_t bytes = 0;
    for (int i = 0; i < kLevels; ++i) {
        const Look look = LevelLook(static_cast<Level>(i));
        if (files[i]->empty() && static_cast<Level>(i) == Level::Normal) {
            faces[i] = faces[static_cast<int>(Level::Side)];
            continue;
        }
        std::string why;
        Loaded *l = nullptr;
        if (!core::diag::Enabled(FontFeature())) {
            why = "switched off after an error";
        }
        else if (!FontNameUsable(*files[i])) {
            why = files[i]->empty() ? "the language does not name one" : "not a file in the language's folder";
        }
        else if ((l = FindOrRead(folder + *files[i], &why)) != nullptr) {
            bool seen = false;
            for (const FontFile *f : counted) {
                seen = seen || f == l->file.get();
            }
            if (!seen) {
                counted.push_back(l->file.get());
                bytes += l->file->Size();
            }
            if (bytes > kMaxSetBytes) {
                why = "the language's fonts are too large together";
            }
            else {
                if (!l->faces[i]) {
                    l->faces[i] = Face::Make(l->file, look, &why);
                }
                faces[i] = l->faces[i].get();
            }
        }
        if (!faces[i]) {
            core_log("language font: %d px, %s: %s; this language's fonts are not used", look.px,
                     files[i]->empty() ? "(none)" : files[i]->c_str(), why.c_str());
            g_loaded.resize(before); // what this call read is in nobody's hands yet
            return false;
        }
    }
    for (int i = 0; i < kLevels; ++i) {
        g_inUse[i] = faces[i];
        const Band &b = faces[i]->Rows();
        core_log("language font: %d px: %s%s, rows %d..%d", LevelLook(static_cast<Level>(i)).px,
                 files[i]->empty() ? names.side.c_str() : files[i]->c_str(),
                 files[i]->empty() ? " (no font of its own)" : "", b.top, b.end);
    }
    ++g_changes;
    return true;
}

void UseNoFonts()
{
    for (Face *&f : g_inUse) {
        f = nullptr;
    }
    ++g_changes;
}

Face *FontOf(Level level)
{
    return core::diag::Enabled(FontFeature()) ? g_inUse[static_cast<int>(level)] : nullptr;
}

unsigned Changes()
{
    return g_changes;
}

int Baseline(const OriginalRows &rows, const Band &band, bool edge)
{
    // Four times the shift: the sum of the four rows is four times the middle of the middles.
    const int four = rows.capitalsTop + rows.capitalsEnd + rows.digitsTop + rows.digitsEnd -
                     2 * (band.top + band.end + (edge ? 1 : 0));
    return four >= 0 ? (four + 3) / 4 : -(-four / 4);
}

} // namespace core::lang::cjk
