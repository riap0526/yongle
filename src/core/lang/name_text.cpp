// See name_text.h.
#include "core/lang/name_text.h"

#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/lang/font_text.h"

#include <map>
#include <memory>
#include <string_view>
#include <utility>

namespace core::lang::name_text {
namespace {

constexpr cjk::Level kLevel = cjk::Level::Normal; // the size of the lists and boxes the names are in
constexpr size_t kMostChosen = 1000;

std::vector<Folder> g_folders;
const unsigned char *g_letters = nullptr;
std::map<std::string, cjk::Face *> g_read;   // by the folder's path; nullptr: cannot be used, not tried again
std::map<std::string, cjk::Face *> g_chosen; // by the whole name
unsigned g_changes = 0;                      // cjk::Changes() when they were chosen

cjk::Face *Boxes()
{
    static const std::unique_ptr<cjk::Face> face = cjk::Face::Boxes(cjk::LevelLook(kLevel));
    return face.get();
}

cjk::Face *Read(const Folder &folder)
{
    const auto known = g_read.find(folder.path);
    if (known != g_read.end()) {
        return known->second;
    }
    return g_read[folder.path] = cjk::LoadFace(folder.path, folder.fonts, kLevel);
}

// The byte the game draws a character of a name with; -1: it is one of the others.
int OwnByte(char32_t character)
{
    const int byte = GameByte(character);
    if (byte == 0xA0) {
        return ' '; // the fonts have no picture of this blank
    }
    return byte > 0x20 && g_letters && g_letters[byte - 0x20] == 0 ? -1 : byte;
}

bool OnlyGameLetters(std::string_view name)
{
    for (size_t at = 0; at < name.size();) {
        const cjk::Decoded d = cjk::Decode(name, at);
        if (GameByte(d.character) < 0) {
            return false;
        }
        at += static_cast<size_t>(d.bytes);
    }
    return true;
}

// How many characters of a name neither the game's fonts nor the face have.
int Missing(std::string_view name, const cjk::Face &face)
{
    int n = 0;
    for (size_t at = 0; at < name.size();) {
        const cjk::Decoded d = cjk::Decode(name, at);
        n += OwnByte(d.character) < 0 && !face.Has(d.character);
        at += static_cast<size_t>(d.bytes);
    }
    return n;
}

cjk::Face *Choose(const std::string &name)
{
    cjk::Face *best = nullptr;
    int fewest = 0;
    const auto better = [&](cjk::Face *face) { // true: it has everything
        const int missing = face ? Missing(name, *face) : 0;
        if (face && (!best || missing < fewest)) {
            best = face;
            fewest = missing;
        }
        return best && fewest == 0;
    };
    if (cjk::LanguageHasFonts() && better(cjk::FontOf(kLevel))) {
        return best;
    }
    for (const Folder &folder : g_folders) {
        if (better(Read(folder))) {
            break;
        }
    }
    return best ? best : Boxes();
}

// The font for a name's letters the game's fonts do not have; nullptr: none can be drawn.
cjk::Face *FaceOf(const std::string &whole)
{
    if (g_changes != cjk::Changes() || g_chosen.size() > kMostChosen) {
        g_changes = cjk::Changes();
        g_chosen.clear();
    }
    const auto [found, added] = g_chosen.try_emplace(whole, nullptr);
    if (added) {
        found->second = Choose(whole);
    }
    return font_text::CanDrawIn() ? found->second : nullptr; // asked last: a font just read may have switched them off
}

// Calls own(bytes) and other(text, letters) for the runs of letters the game's fonts have and have not.
template <typename OwnRun, typename OtherRun>
void Runs(const std::string &part, const std::string &whole, const OwnRun &own, const OtherRun &other)
{
    if (OnlyGameLetters(whole)) {
        if (!part.empty()) {
            own(GameBytes(part));
        }
        return;
    }
    std::string bytes;
    size_t start = 0;
    int letters = 0;
    const auto end = [&](size_t at) {
        if (!bytes.empty()) {
            own(bytes);
        }
        else if (letters) {
            other(part.substr(start, at - start), letters);
        }
        bytes.clear();
        letters = 0;
        start = at;
    };
    for (size_t at = 0; at < part.size();) {
        const cjk::Decoded d = cjk::Decode(part, at);
        const int byte = OwnByte(d.character);
        if (byte < 0 ? !bytes.empty() : letters != 0) {
            end(at);
        }
        if (byte < 0) {
            ++letters;
        }
        else {
            bytes += static_cast<char>(byte);
        }
        at += static_cast<size_t>(d.bytes);
    }
    end(part.size());
}

std::string Unknown(int letters)
{
    return std::string(static_cast<size_t>(letters), '?');
}

} // namespace

void SetFolders(std::vector<Folder> folders, const unsigned char *letters)
{
    g_letters = letters;
    g_folders = std::move(folders);
    g_chosen.clear();
}

int Width(const std::string &part, const std::string &whole, const Own &own)
{
    int width = 0;
    Runs(
        part, whole, [&](const std::string &bytes) { width += own.width(bytes.c_str()); },
        [&](const std::string &text, int letters) {
            cjk::Face *face = FaceOf(whole);
            width += face ? font_text::WidthIn(face, text) : own.width(Unknown(letters).c_str());
        });
    return width;
}

int Draw(const std::string &part, const std::string &whole, int x, int y, int font, const Own &own)
{
    const auto game = [&](const std::string &bytes) {
        own.draw(bytes.c_str(), x);
        x += own.width(bytes.c_str());
    };
    Runs(part, whole, game, [&](const std::string &text, int letters) {
        cjk::Face *face = FaceOf(whole);
        if (face && font_text::DrawIn(face, text, x, y, font)) {
            x += font_text::WidthIn(face, text);
        }
        else {
            game(Unknown(letters));
        }
    });
    return x;
}

} // namespace core::lang::name_text
