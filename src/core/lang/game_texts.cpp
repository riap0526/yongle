// See game_texts.h.
#include "core/lang/game_texts.h"

#include "core/diag/guard.h"
#include "core/hook/site.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/lang/pack.h"
#include "core/lang/print_code.h"
#include "core/lang/strings.h"
#include "core/log.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <utility>

namespace core::lang::game_texts {
namespace {

using core::site::At;

core::diag::Feature g_feature{"the game's texts in lines (core/lang/game_texts)"};
const Game *g_game = nullptr;

// *Text.eng: 28 bytes, the groups, the texts. *MM.eng: 24 bytes, 1000 messages of 80, the texts.
constexpr size_t kGroups = 1000, kGroupsAt = 0x1c, kGroupsSize = kGroups * 8, kTextsAt = kGroupsAt + kGroupsSize;
constexpr size_t kMessages = 1000, kMessagesAt = 0x18, kMessageSize = 80, kMessageTextsAt = 0x13898;
constexpr std::pair<const char *, size_t> kFields[] = {{"title", 0x44}, {"subtitle", 0x48}, {"body", 0x4c}};
constexpr size_t kFieldCount = 3, kTitle = 0;

uint32_t U32(const char *at)
{
    uint32_t v = 0;
    std::memcpy(&v, at, sizeof(v));
    return v;
}

std::string Lower(std::string_view s)
{
    std::string out(s);
    for (char &c : out) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    }
    return out;
}

bool Digit(char c)
{
    return c >= '0' && c <= '9';
}

// The length of the [tag] at text[at], 0: none.
size_t TagAt(std::string_view text, size_t at)
{
    for (size_t i = at + 1; i < text.size(); ++i) {
        const char c = text[i];
        if (c == ']') {
            return i > at + 1 ? i + 1 - at : 0;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (Digit(c) && i > at + 1))) {
            return 0;
        }
    }
    return 0;
}

// What the game reads in a text besides its letters.
struct Codes {
    std::vector<std::string> values; // the numbers and names put in, in their order: they are taken by it
    std::vector<std::string> links, tags;
    int percents = 0;       // "%%"
    bool loosePercent = false; // a '%' that is no format code
    bool looseBracket = false; // a '[' that starts no tag
};

Codes CodesOf(std::string_view text)
{
    Codes c;
    for (size_t at = 0; at < text.size();) {
        size_t n = 0;
        if (text[at] == '%') {
            n = PrintCode(text, at);
            if (n == 2 && text[at + 1] == '%') {
                ++c.percents;
            }
            else if (n > 0) {
                c.values.emplace_back(text.substr(at, n));
            }
            else {
                c.loosePercent = true;
            }
        }
        else if (text[at] == '#') {
            n = 1;
            c.values.emplace_back("#");
        }
        else if (text[at] == '@' && at + 1 < text.size() && Digit(text[at + 1])) {
            for (n = 2; at + n < text.size() && Digit(text[at + n]);) {
                ++n;
            }
            c.links.emplace_back(text.substr(at, n));
        }
        else if (text[at] == '[') {
            n = TagAt(text, at);
            if (n > 0) {
                c.tags.push_back(Lower(text.substr(at, n)));
            }
            else {
                c.looseBracket = true;
            }
        }
        at += n > 0 ? n : 1;
    }
    // The goods with their unit and without it: a language may need the other one.
    std::replace(c.tags.begin(), c.tags.end(), std::string("[itemshort]"), std::string("[item]"));
    std::sort(c.tags.begin(), c.tags.end());
    return c;
}

void Left(Result *r, std::string_view key, const char *why)
{
    if (r->left++ == 0) {
        r->first = std::string(key) + ": " + why;
    }
}

// A translation the game cuts: told, for whoever makes the language.
void NoteRoom(const Lines &lines, std::string_view key, size_t bytes, int most)
{
    static int s_noted = 0;
    if (static_cast<int>(bytes) > most && s_noted < 40) {
        ++s_noted;
        core_log("language: %s: %.*s has %d bytes and the game has room for %d: it is cut", lines.name.c_str(),
                 static_cast<int>(key.size()), key.data(), static_cast<int>(bytes), most);
    }
}

void Tell(const char *name, const Lines &lines, const Result &r)
{
    if (r.left == 0) {
        core_log("language: %s: %d texts from %s", name, r.used, lines.name.c_str());
    }
    else {
        core_log("language: %s: %d texts from %s; %d stay in English (the first: %s)", name, r.used, lines.name.c_str(), r.left,
                 r.first.c_str());
    }
}

// A translation that is not used because the game has no room for it.
void NotedTooLong(const Lines &lines, const text_room::Text &text, const text_room::TooLong &tooLong)
{
    static int s_noted = 0;
    if (s_noted < 40) {
        ++s_noted;
        core_log("language: %s: %s; the English is used", lines.name.c_str(), text_room::Tell(text, tooLong).c_str());
    }
}

// A zero that ends a text for the game: not one after a control character.
bool Ends(std::string_view texts, size_t at)
{
    const unsigned char before = at > 0 ? static_cast<unsigned char>(texts[at - 1]) : 0;
    return texts[at] == '\0' && (before >= 0x20 || before == 0);
}

bool IsFixed(const Game &game, bool editor, int group, int index)
{
    const auto is = [=](const Fixed &f) { return f.group == group && (f.index < 0 || f.index == index); };
    return std::any_of(game.fixed, game.fixed + game.fixedCount, is) ||
           (editor && std::any_of(game.editorFixed, game.editorFixed + game.editorFixedCount, is));
}

bool Same(std::string_view a, std::string_view b)
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

// How many of the mistakes in the text of that name are put right in *out; 0: it is not touched.
int Corrected(const Wrongs &wrong, std::string_view name, std::string_view english, std::string *out)
{
    int right = 0;
    std::string text, print;
    for (int i = 0; i < wrong.count; ++i) {
        const Wrong &w = wrong.rows[i];
        if (static_cast<size_t>(w.bytes) != english.size() || !Same(w.name, name)) {
            continue;
        }
        if (print.empty()) {
            print = Fingerprint(english);
            text = english;
        }
        if (print != w.fingerprint) {
            continue;
        }
        const size_t at = text.find(w.wrong);
        if (at == std::string::npos || text.find(w.wrong, at + 1) != std::string::npos) {
            core_log("language: %s: \"%s\" is not in it exactly once; it stays", w.name, w.wrong);
            continue;
        }
        text.replace(at, std::strlen(w.wrong), w.right);
        ++right;
    }
    if (right > 0) {
        *out = text;
    }
    return right;
}

// One of the texts of a file of the game, in their order.
struct Piece {
    std::string_view whole; // as it is there
    size_t control;         // the control characters it begins with
    int group, index;
    bool ends, fixed;       // a zero is after it; it stays as it is
    bool translated = false;
    std::string text = {};  // when translated
    const char *why = nullptr;
    size_t bytes = 0, most = 0; // kNoRoom
};

// Without a translation, but nobody has to translate it.
bool NeedsNone(const Game &game, const Piece &p)
{
    return p.why == kNoTranslation && std::any_of(game.same, game.same + game.sameCount, [&p](const SameTexts &s) {
               return s.group == p.group && p.index >= s.first && p.index <= s.last;
           });
}

// Those that the game has no room for are English again.
void KeepRoom(std::vector<Piece> *pieces, const Lines &lines, const text_room::Rooms &rooms, bool editor, bool log)
{
    std::vector<text_room::Text> texts;
    std::vector<size_t> which;
    for (size_t i = 0; i < pieces->size(); ++i) {
        const Piece &p = (*pieces)[i];
        if (p.group >= 0) {
            const size_t english = p.whole.size() - p.control;
            texts.push_back(text_room::Text{p.group, p.index, english, p.translated ? p.text.size() : english});
            which.push_back(i);
        }
    }
    for (const text_room::TooLong &t : text_room::Check(rooms, texts, editor)) {
        Piece &p = (*pieces)[which[t.text]];
        p.translated = false;
        p.why = kNoRoom;
        p.bytes = t.bytes;
        p.most = t.most;
        if (log) {
            NotedTooLong(lines, texts[t.text], t);
        }
    }
}

// The room when a translation has more bytes, else 0.
size_t CutAt(size_t bytes, int most)
{
    return static_cast<int>(bytes) > most ? static_cast<size_t>(most) : 0;
}

// english: as the game has it; right: with its mistakes put right, empty when it has none.
Told TellOf(std::string key, std::string_view english, const std::string &right, const char *why)
{
    return Told{std::move(key), right.empty() ? std::string(english) : right, Fingerprint(english), why};
}

// A file of the game to make again: a language's lines, or none of them and only the mistakes to put right.
struct Again {
    FileLines given;
    bool language = false; // the lines are a language's
};

Again Source(const char *name, const Wrongs &wrong)
{
    static const Lines kNone;
    Again a{GivenLines(name)};
    a.language = a.given.lines != nullptr;
    if (!a.language && wrong.count > 0) {
        if (EnglishFile(name, &a.given.english)) {
            a.given.lines = &kNone;
        }
        else {
            core_log("language: %s: the mistakes in the English stay (the file could not be read)", name);
        }
    }
    return a;
}

void TellRight(const char *name, const Result &result, const Wrongs &wrong)
{
    if (result.right > 0) {
        core_log("language: %s: %d of the %d mistakes in the English put right", name, result.right, wrong.count);
    }
}

// What the game adds to its buffer to come to ours.
uint32_t OffsetTo(const char *ours, unsigned long buffer)
{
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ours)) - static_cast<uint32_t>(*At<DWORD>(buffer));
}

// made is kept for as long as the program runs.
const char *Keep(const std::string &made)
{
    char *kept = new char[made.size() + 1];
    std::memcpy(kept, made.data(), made.size());
    kept[made.size()] = '\0';
    return kept;
}

struct Job {
    const char *name;
    const EventName *names = nullptr;
    const char **sentences = nullptr;
    int count = 0;
};

void NotMade(const char *name)
{
    core_log("language: %s: the English texts (the file is not as expected)", name);
    NoteLeft(name, 1);
}

void TextsNow(void *p)
{
    const char *name = static_cast<Job *>(p)->name;
    const auto [given, language] = Source(name, g_game->wrongTexts);
    char *index = At<char>(g_game->textIndex);
    if (!given.lines || *At<DWORD>(g_game->text) == 0 || given.english.size() < kTextsAt ||
        std::memcmp(index, given.english.data() + kGroupsAt, kGroupsSize) != 0) {
        return; // the game has not loaded it, or it has ours already
    }
    MadeTexts made;
    Result result;
    const bool editor = g_game->editorFile && Lower(name) == Lower(g_game->editorFile);
    if (!MakeTexts(given.english, *given.lines, given.letters, *g_game, &made, &result, editor)) {
        NotMade(name);
        return;
    }
    if (!language && result.right == 0) {
        return;
    }
    const uint32_t base = OffsetTo(Keep(made.texts), g_game->text);
    for (size_t g = 0; g < kGroups; ++g) {
        if (made.offsets[g] != kStays) {
            const uint32_t offset = base + made.offsets[g];
            std::memcpy(index + 8 * g, &offset, sizeof(offset));
        }
    }
    TellRight(name, result, g_game->wrongTexts);
    if (language) {
        Tell(name, *given.lines, result);
        NoteLeft(name, result.left);
    }
}

void MessagesNow(void *p)
{
    const char *name = static_cast<Job *>(p)->name;
    const auto [given, language] = Source(name, g_game->wrongMessages);
    char *index = At<char>(g_game->messagesIndex);
    if (!given.lines || *At<DWORD>(g_game->messages) == 0 || given.english.size() < kMessageTextsAt ||
        std::memcmp(index, given.english.data(), kMessageTextsAt) != 0) {
        return;
    }
    MadeMessages made;
    Result result;
    if (!MakeMessages(given.english, *given.lines, given.letters, *g_game, &made, &result)) {
        NotMade(name);
        return;
    }
    if (!language && result.right == 0) {
        return;
    }
    const uint32_t base = OffsetTo(Keep(made.texts), g_game->messages);
    for (size_t i = 0; i < made.offsets.size(); ++i) {
        if (made.offsets[i] != 0) {
            const uint32_t offset = base + made.offsets[i];
            std::memcpy(index + kMessagesAt + kMessageSize * (i / kFieldCount) + kFields[i % kFieldCount].second, &offset,
                        sizeof(offset));
        }
    }
    TellRight(name, result, g_game->wrongMessages);
    if (language) {
        Tell(name, *given.lines, result);
        NoteLeft(name, result.left);
    }
}

// The tags a translation may have because the English has them wrong or not at all.
Tags RightTags(const Game &game, const std::string &name, const std::string &fingerprint)
{
    Tags tags;
    for (int i = 0; i < game.wrongEvents.count; ++i) {
        const Wrong &w = game.wrongEvents.rows[i];
        if (fingerprint == w.fingerprint && Same(name, w.name)) {
            const Tags more = CodesOf(w.right).tags;
            tags.insert(tags.end(), more.begin(), more.end());
        }
    }
    return tags;
}

void EventsNow(void *p)
{
    const Job &job = *static_cast<Job *>(p);
    const FileLines given = GivenLines(job.name);
    if (!given.lines || !job.names || !job.sentences) {
        return;
    }
    MadeEvents made;
    Result result;
    MakeEvents(job.names, job.sentences, job.count, *given.lines, given.letters, *g_game, &made, &result);
    const char *kept = Keep(made.texts);
    for (const auto &[i, at] : made.places) {
        job.sentences[i] = kept + at;
    }
    Tell(job.name, *given.lines, result);
    NoteLeft(job.name, result.left);
}

void PutRightNow(void *p)
{
    const Job &job = *static_cast<Job *>(p);
    int right = 0;
    for (int i = 0; i < job.count; ++i) {
        if (!job.sentences[i] || !job.names[i].name) {
            continue;
        }
        std::string text;
        if (const int n = Corrected(g_game->wrongEvents, job.names[i].name, job.sentences[i], &text)) {
            job.sentences[i] = Keep(text);
            right += n;
        }
    }
    core_log("language: %d of the %d mistakes in the English event messages put right", right, g_game->wrongEvents.count);
}

void Run(void (*what)(void *), Job job)
{
    if (!g_game || !job.name || !*job.name || !core::diag::Enabled(g_feature)) { // "": the game loads no such file this time
        return;
    }
    if (!core::diag::Guarded(g_feature, what, &job)) {
        core_log("language: %s: the English texts (an error)", job.name);
        NoteLeft(job.name, 1);
    }
}

} // namespace

void MakeEvents(const EventName *names, const char *const *sentences, int count, const Lines &lines, const Letters &letters,
                const Game &game, MadeEvents *made, Result *result, AllTold *told)
{
    for (int i = 0; i < count; ++i) {
        if (!sentences[i] || !names[i].name) {
            continue;
        }
        const std::string name = Lower(names[i].name);
        const std::string_view english = sentences[i];
        // A name that is in the file again has a line for each of its sentences; the game keeps the last one.
        std::string key = name;
        const std::string print = Fingerprint(english);
        const Tags tags = RightTags(game, name, print);
        for (int n = 2; n <= 9; ++n) {
            const auto it = lines.entries.find(key);
            if (it == lines.entries.end() || it->second.fingerprint == print) {
                break;
            }
            key = name + "#" + std::to_string(n);
        }
        if (lines.entries.find(key) == lines.entries.end()) {
            key = name;
        }
        const char *why = nullptr;
        std::string text;
        const bool translated = Translate(lines, letters, Asked{key, english, &tags}, &text, &why);
        const bool title = name.find("_title") != std::string::npos || name.find("_reason") != std::string::npos;
        const int most = title ? game.titleMost : game.eventMost;
        if (told && (translated || why)) {
            std::string right;
            Corrected(game.wrongEvents, name, english, &right);
            told->push_back(TellOf(key, english, right, why));
            told->back().bytes = text.size();
            told->back().most = translated ? CutAt(text.size(), most) : 0;
        }
        if (translated) {
            if (!told) {
                NoteRoom(lines, key, text.size(), most);
            }
            made->places.emplace_back(i, made->texts.size());
            made->texts.append(text.c_str(), text.size() + 1);
            ++result->used;
        }
        else if (why) {
            Left(result, key, why);
        }
    }
}

void Attach(const Game &game)
{
    g_game = &game;
}

bool Supported()
{
    return g_game != nullptr;
}

const Game *Attached()
{
    return g_game;
}

bool PutsRight()
{
    return g_game && g_game->wrongEvents.count + g_game->wrongTexts.count + g_game->wrongMessages.count + g_game->wrongAdventures.count > 0;
}

Lines ReadLines(const std::string &name, std::string_view file, bool log)
{
    Lines out{name, {}};
    if (file.substr(0, 3) == "\xEF\xBB\xBF") {
        file.remove_prefix(3);
    }
    int notUnderstood = 0, first = 0;
    for (int number = 1; !file.empty(); ++number) {
        const size_t end = file.find('\n');
        std::string_view line = file.substr(0, end);
        file.remove_prefix(end == std::string_view::npos ? file.size() : end + 1);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        Line l;
        const LineKind kind = ReadLine(line, &l);
        if (kind == LineKind::Text) {
            out.entries[Lower(l.key)] = Entry{std::move(l.fingerprint), std::move(l.text)};
        }
        else if (kind == LineKind::NotUnderstood && notUnderstood++ == 0) {
            first = number;
        }
    }
    if (log && notUnderstood > 0) {
        core_log("language: %s: %d lines are not \"<key> <fingerprint> [r] = <translation>\" (the first: %d)", name.c_str(),
                 notUnderstood, first);
    }
    return out;
}

const char *Prepare(std::string *text, const Letters &letters, std::string_view english)
{
    // The game does not see the end of a text after a control character.
    while (!text->empty() && static_cast<unsigned char>(text->back()) < 0x20) {
        text->pop_back();
    }
    if (text->empty()) {
        return kNoTranslation;
    }
    if (text->find('\0') != std::string::npos || cjk::Classify(*text) == cjk::Kind::OneByte) {
        return kNotUtf8;
    }
    if (letters.ownFonts) {
        return nullptr;
    }
    std::replace(text->begin(), text->end(), '\t', ' '); // three of the game's own texts have one
    unsigned char table[224]; // from 0x20 on
    if (letters.table) {
        std::memcpy(table, letters.table, sizeof(table));
        const auto allow = [&table](std::string_view from) {
            for (const char c : from) {
                if (static_cast<unsigned char>(c) >= 0x20) {
                    table[static_cast<unsigned char>(c) - 0x20] = 1;
                }
            }
        };
        allow(english);
        if (!CodesOf(*text).tags.empty()) {
            allow("[]_");
        }
    }
    char32_t missing = 0;
    if (!Showable(text, letters.table ? table : nullptr, &missing)) {
        return kNoLetters;
    }
    *text = GameBytes(*text);
    return nullptr;
}

const char *Misfit(std::string_view english, std::string_view translation, const Tags *tags)
{
    const Codes e = CodesOf(english), t = CodesOf(translation);
    if (e.values != t.values) {
        return "its values (%d, %s, #) are not the English text's in the same order";
    }
    if (e.percents != t.percents) {
        return "it has more or fewer %% than the English text";
    }
    if (!e.values.empty() && t.loosePercent && !e.loosePercent) {
        return "a '%' that is not the English text's";
    }
    for (const std::string &link : e.links) {
        if (std::find(t.links.begin(), t.links.end(), link) == t.links.end()) {
            return "a link of the English text (@ and a number) is not in it";
        }
    }
    for (const std::string &link : t.links) {
        if (link.size() > 4) { // "@999" is the last one: the game takes the number without a look at how many there are
            return "a link to a message that cannot be";
        }
    }
    if (tags) {
        if (t.looseBracket) {
            return "a '[' that starts no [tag]";
        }
        for (const std::string &tag : t.tags) {
            if (std::find(tags->begin(), tags->end(), tag) == tags->end() &&
                std::find(e.tags.begin(), e.tags.end(), tag) == e.tags.end()) {
                return "a [tag] that is not in the English text";
            }
        }
    }
    else if (e.tags != t.tags) {
        return "its [tags] are not the English text's";
    }
    return nullptr;
}

bool Translate(const Lines &lines, const Letters &letters, const Asked &asked, std::string *out, const char **why)
{
    *why = nullptr;
    if (asked.english.find_first_not_of(" \t\r\n") == std::string_view::npos) {
        return false;
    }
    const auto it = lines.entries.find(asked.key);
    if (it == lines.entries.end() || it->second.text.empty()) {
        *why = kNoTranslation;
        return false;
    }
    const Entry &e = it->second;
    if (e.fingerprint != "-" && e.fingerprint != Fingerprint(asked.english)) {
        *why = kOtherEnglish;
        return false;
    }
    *why = Misfit(asked.english, e.text, asked.tags);
    if (!*why) {
        *out = e.text;
        *why = Prepare(out, letters, asked.english);
    }
    if (!*why && text_room::Far(asked.english.size(), out->size())) {
        *why = "it is many times as long as the English text";
    }
    return !*why;
}

bool MakeTexts(const std::string &english, const Lines &lines, const Letters &letters, const Game &game, MadeTexts *made,
               Result *result, bool editor, AllTold *told)
{
    if (english.size() <= kTextsAt) {
        return false;
    }
    const std::string_view texts = std::string_view(english).substr(kTextsAt);
    // Where each group starts. Groups that start at the same place are the same texts; the one with a count has the keys.
    std::map<uint32_t, int> starts;
    std::vector<uint32_t> old(kGroups);
    for (size_t g = 0; g < kGroups; ++g) {
        const char *at = english.data() + kGroupsAt + 8 * g;
        old[g] = U32(at);
        const auto [it, added] = starts.emplace(old[g], U32(at + 4) > 0 ? static_cast<int>(g) : -1);
        if (!added && U32(at + 4) > 0) {
            it->second = static_cast<int>(g);
        }
    }
    // Every text in its order, also those after a group's count: the game can come to them from the group before.
    std::vector<Piece> pieces;
    std::map<uint32_t, size_t> first; // a group's first text, by where the group starts
    int group = -1, index = 0;
    bool passed = false; // the text before is a name and empty: the game passes over it and takes this one
    for (size_t at = 0; at < texts.size();) {
        const auto start = starts.find(static_cast<uint32_t>(at));
        if (start != starts.end()) {
            group = start->second;
            index = 0;
            first[start->first] = pieces.size();
        }
        size_t end = at;
        while (end < texts.size() && !Ends(texts, end)) {
            ++end;
            if (starts.count(static_cast<uint32_t>(end))) {
                break; // a group that starts inside of a text: it is found there too
            }
        }
        const std::string_view whole = texts.substr(at, end - at);
        size_t control = 0;
        while (control < whole.size() && static_cast<unsigned char>(whole[control]) < 0x20) {
            ++control;
        }
        const std::string_view text = whole.substr(control);
        const bool ends = end < texts.size() && Ends(texts, end);
        const bool fixed = passed || IsFixed(game, editor, group, index);
        passed = fixed && text.empty();
        Piece piece{whole, control, group, index, ends, fixed || group < 0 || !ends};
        if (!piece.fixed) {
            const std::string key = std::to_string(group) + "." + std::to_string(index);
            piece.translated = Translate(lines, letters, Asked{key, text, nullptr}, &piece.text, &piece.why);
        }
        pieces.push_back(std::move(piece));
        ++index;
        at = ends ? end + 1 : end;
    }
    if (game.rooms) {
        KeepRoom(&pieces, lines, *game.rooms, editor, !told);
    }

    made->texts.assign(1, '\0');
    made->texts.reserve(texts.size() * 2);
    std::vector<uint32_t> places(pieces.size());
    std::map<std::pair<int, int>, Told> byNumber;
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Piece &p = pieces[i];
        const std::string key = std::to_string(p.group) + "." + std::to_string(p.index);
        const auto line = lines.entries.find(key);
        const bool name = p.fixed && IsFixed(game, editor, p.group, p.index) && line != lines.entries.end() && !line->second.text.empty();
        if (told && (p.translated || p.why || name)) {
            const std::string_view text = p.whole.substr(p.control);
            std::string right;
            Corrected(game.wrongTexts, key, text, &right);
            Told t = TellOf(key, text, right, name ? kIsName : p.why);
            t.bytes = p.translated ? p.text.size() : p.bytes;
            t.most = p.translated && p.group == game.noticeGroup ? CutAt(p.text.size(), game.noticeMost) : p.most;
            t.needsNone = NeedsNone(game, p);
            byNumber.insert_or_assign({p.group, p.index}, std::move(t));
        }
        places[i] = static_cast<uint32_t>(made->texts.size());
        if (p.translated) {
            made->texts.append(p.whole.substr(0, p.control));
            made->texts += p.text;
            ++result->used;
            if (p.group == game.noticeGroup && !told) {
                NoteRoom(lines, key, p.text.size(), game.noticeMost);
            }
        }
        else {
            std::string text;
            const int right = p.fixed ? 0 : Corrected(game.wrongTexts, key, p.whole.substr(p.control), &text);
            made->texts.append(right > 0 ? p.whole.substr(0, p.control) : p.whole);
            if (right > 0) {
                made->texts += text;
                result->right += right;
            }
            if (p.why && !NeedsNone(game, p)) {
                Left(result, key, p.why);
            }
        }
        if (p.ends) {
            made->texts += '\0';
        }
    }
    for (auto &[number, t] : byNumber) {
        told->push_back(std::move(t));
    }
    made->texts.append("\0 \0", 3); // a text asked for past the end finds one
    made->offsets.resize(kGroups);
    for (size_t g = 0; g < kGroups; ++g) {
        const auto it = first.find(old[g]);
        if (it == first.end() && U32(english.data() + kGroupsAt + 8 * g + 4) > 0) {
            return false; // it starts outside of the texts
        }
        made->offsets[g] = it == first.end() ? kStays : places[it->second];
    }
    return true;
}

bool MakeMessages(const std::string &english, const Lines &lines, const Letters &letters, const Game &game, MadeMessages *made,
                  Result *result, AllTold *told)
{
    if (english.size() <= kMessageTextsAt) {
        return false;
    }
    made->texts.assign(1, '\0');
    made->offsets.assign(kMessages * kFieldCount, 0);
    for (size_t m = 0; m < kMessages; ++m) {
        for (size_t f = 0; f < kFieldCount; ++f) {
            const uint32_t offset = U32(english.data() + kMessagesAt + kMessageSize * m + kFields[f].second);
            if (offset == 0 || offset >= english.size() - kMessageTextsAt) {
                continue;
            }
            const std::string key = std::to_string(m) + "." + kFields[f].first;
            const char *text = english.c_str() + kMessageTextsAt + offset, *why = nullptr;
            std::string shown;
            bool translated = Translate(lines, letters, Asked{key, text, nullptr}, &shown, &why);
            const size_t most = translated && f == kTitle && game.rooms
                                    ? text_room::TitleTooLong(*game.rooms, static_cast<int>(m), std::strlen(text), shown.size())
                                    : 0;
            if (most > 0) {
                translated = false;
                why = kNoRoom;
                if (!told) {
                    core_log("language: %s: %s has %d bytes and the game has room for %d; the English is used", lines.name.c_str(), key.c_str(),
                             static_cast<int>(shown.size()), static_cast<int>(most));
                }
            }
            if (told && (translated || why)) {
                std::string put;
                Corrected(game.wrongMessages, key, text, &put);
                told->push_back(TellOf(key, text, put, why));
                told->back().bytes = shown.size();
                told->back().most = most;
            }
            const int right = translated ? 0 : Corrected(game.wrongMessages, key, text, &shown);
            if (translated || right > 0) {
                made->offsets[kFieldCount * m + f] = static_cast<uint32_t>(made->texts.size());
                made->texts.append(shown.c_str(), shown.size() + 1);
            }
            result->used += translated;
            result->right += right;
            if (!translated && why) {
                Left(result, key, why);
            }
        }
    }
    return true;
}

void Texts(const char *name)
{
    Run(&TextsNow, Job{name});
}

void PutRight(const EventName *names, const char **sentences, int count)
{
    if (PutsRight() && names && sentences && core::diag::Enabled(g_feature)) {
        Job job{nullptr, names, sentences, count};
        core::diag::Guarded(g_feature, &PutRightNow, &job);
    }
}

void Messages(const char *name)
{
    Run(&MessagesNow, Job{name});
}

void Events(const char *name, const EventName *names, const char **sentences, int count)
{
    Run(&EventsNow, Job{name, names, sentences, count});
}

bool RightAdventure(std::string_view adventure, std::string_view field, std::string_view english, std::string *out)
{
    if (!g_game || g_game->wrongAdventures.count == 0 || !core::diag::Enabled(g_feature)) {
        return false;
    }
    struct Field {
        std::string name;
        std::string_view english;
        std::string *out;
        int right;
    } f{std::string(adventure) + ":" + std::string(field), english, out, 0};
    const auto now = [](void *p) {
        Field &to = *static_cast<Field *>(p);
        to.right = Corrected(g_game->wrongAdventures, to.name, to.english, to.out);
    };
    return core::diag::Guarded(g_feature, now, &f) && f.right > 0;
}

} // namespace core::lang::game_texts
