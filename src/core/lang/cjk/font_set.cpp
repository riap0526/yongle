// See font_set.h.
#include "core/lang/cjk/font_set.h"

#include "core/diag/guard.h"
#include "core/lang/cjk/utf8.h"
#include "core/log.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <vector>

namespace core::lang::cjk {

struct FontSet {
    Face *faces[kLevels];
};

namespace {

constexpr size_t kMaxSetBytes = 64u * 1024 * 1024; // of one language's files

struct Loaded {
    std::string path;
    std::shared_ptr<const FontFile> file;
    std::unique_ptr<Face> faces[kLevels];
};

std::vector<std::unique_ptr<Loaded>> g_loaded; // every font file loaded so far
std::vector<std::unique_ptr<FontSet>> g_sets;
const FontSet *g_inUse = nullptr, *g_spare = nullptr;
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
    case Level::Heading:
        return {20, true, true};
    case Level::Title:
        break;
    }
    return {24, true, true};
}

const FontSet *LoadFonts(const std::string &folder, const FontNames &names)
{
    const std::string *files[kLevels] = {&names.side, &names.normal, &names.text, &names.title, &names.title};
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
            return nullptr;
        }
    }
    for (const auto &s : g_sets) {
        if (std::equal(std::begin(faces), std::end(faces), std::begin(s->faces))) {
            return s.get(); // loaded before
        }
    }
    for (int i = 0; i < kLevels; ++i) {
        const Band &b = faces[i]->Rows();
        core_log("language font: %d px: %s%s, rows %d..%d", LevelLook(static_cast<Level>(i)).px,
                 files[i]->empty() ? names.side.c_str() : files[i]->c_str(),
                 files[i]->empty() ? " (no font of its own)" : "", b.top, b.end);
    }
    auto set = std::make_unique<FontSet>();
    std::copy(std::begin(faces), std::end(faces), std::begin(set->faces));
    g_sets.push_back(std::move(set));
    return g_sets.back().get();
}

Face *LoadFace(const std::string &folder, const FontNames &names, Level level)
{
    if (level == Level::Normal && names.normal.empty()) {
        level = Level::Side;
    }
    const std::string &name = level == Level::Side     ? names.side
                              : level == Level::Normal ? names.normal
                              : level == Level::Text   ? names.text
                                                       : names.title;
    const std::string path = folder + name;
    const int i = static_cast<int>(level);
    size_t bytes = 0;
    bool known = false;
    for (const auto &l : g_loaded) {
        bytes += l->file->Size();
        known = known || l->path == path;
    }
    std::string why;
    Loaded *l = nullptr;
    if (!core::diag::Enabled(FontFeature())) {
        why = "switched off after an error";
    }
    else if (!FontNameUsable(name)) {
        why = "not a file in the language's folder";
    }
    else if (!known && bytes > kMaxSetBytes) {
        why = "the fonts read so far are too large together";
    }
    else if ((l = FindOrRead(path, &why)) != nullptr && !l->faces[i]) {
        l->faces[i] = Face::Make(l->file, LevelLook(level), &why);
    }
    Face *face = l ? l->faces[i].get() : nullptr;
    core_log("language font: %d px of %s: %s", LevelLook(level).px, path.c_str(), face ? "read, for names" : why.c_str());
    return face;
}

void UseSet(const FontSet *fonts)
{
    g_inUse = fonts;
    ++g_changes;
}

void UseSpare(const FontSet *fonts)
{
    g_spare = fonts;
    ++g_changes;
}

bool UseFonts(const std::string &folder, const FontNames &names)
{
    const FontSet *fonts = LoadFonts(folder, names);
    if (fonts) {
        UseSet(fonts);
    }
    return fonts != nullptr;
}

void UseNoFonts()
{
    UseSet(nullptr);
}

Face *FontOf(Level level)
{
    const FontSet *fonts = g_inUse ? g_inUse : g_spare;
    return fonts && core::diag::Enabled(FontFeature()) ? fonts->faces[static_cast<int>(level)] : nullptr;
}

bool LanguageHasFonts()
{
    return g_inUse && core::diag::Enabled(FontFeature());
}

bool HasAll(Level level, std::string_view text)
{
    const Face *face = FontOf(level);
    for (size_t at = 0; face && at < text.size();) {
        const Decoded d = Decode(text, at);
        if (!face->Has(d.character)) {
            return false;
        }
        at += static_cast<size_t>(d.bytes);
    }
    return face != nullptr;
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
