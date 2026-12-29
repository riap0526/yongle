// The game's texts that are names to it, always in English: see originals.h.
#include "core/lang/originals.h"

#include "core/diag/guard.h"
#include "core/hook/site.h"
#include "core/log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

namespace core::lang::originals {
namespace {

using core::site::At;

core::diag::Feature g_feature{"the names among the game's texts (core/lang/originals)"};

// A text file: 28 bytes, each group's offset and number of texts (8 bytes a group), the texts. There can be more texts
// after a group's than its number says, and not as many in every language.
constexpr size_t kHead = 28, kGroups = 1000, kTexts = kHead + kGroups * 8;
constexpr DWORD kLargest = 16u << 20;

std::string g_file, g_base;
unsigned long g_text = 0, g_index = 0;
std::map<std::string, std::string> g_files; // each read once; never freed

const std::string *File(const char *name)
{
    const auto known = g_files.find(name);
    if (known != g_files.end()) {
        return known->second.empty() ? nullptr : &known->second;
    }
    std::string &text = g_files[name];
    const HANDLE f = CreateFileA((g_base + name).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        const DWORD size = GetFileSize(f, nullptr);
        DWORD got = 0;
        if (size > kTexts && size < kLargest) {
            text.resize(size);
            if (!ReadFile(f, text.data(), size, &got, nullptr) || got != size) {
                text.clear();
            }
        }
        CloseHandle(f);
    }
    if (text.empty()) {
        core_log("language: %s cannot be read for the names in it", name);
        return nullptr;
    }
    return &text;
}

uint32_t Offset(const char *index, int group)
{
    uint32_t v = 0;
    std::memcpy(&v, index + 8 * static_cast<size_t>(group), sizeof(v));
    return v;
}

size_t Count(const char *index, int group)
{
    uint32_t v = 0;
    std::memcpy(&v, index + 8 * static_cast<size_t>(group) + 4, sizeof(v));
    return v;
}

// A zero that ends a text for lang_get_string: not one after a control character.
bool Ends(const char *p)
{
    const unsigned char before = static_cast<unsigned char>(p[-1]);
    return *p == 0 && (before >= 0x20 || before == 0);
}

// A group's texts, each with its zero, up to where the next group starts. index: the groups' offsets, texts: the size of
// all texts (0: not known; the last group has none then).
std::vector<std::string> Group(const char *index, const char *text, size_t size, int group)
{
    const uint32_t from = Offset(index, group);
    uint32_t to = size ? static_cast<uint32_t>(size) : 0;
    for (int g = 0; g < static_cast<int>(kGroups); ++g) {
        const uint32_t o = Offset(index, g);
        if (o > from && (to == 0 || o < to)) {
            to = o;
        }
    }
    std::vector<std::string> out;
    uint32_t start = from;
    for (uint32_t at = from; from > 0 && at < to; ++at) {
        if (Ends(text + at)) {
            out.emplace_back(text + start, at + 1 - start);
            start = at + 1;
        }
    }
    return out;
}

// The text the game finds for (group, index) in a whole text file: where that text is empty, the next one that is not.
// nullptr: none up to the end of the file.
const char *Found(const std::string &file, int group, int index)
{
    const char *at = file.data() + kTexts + Offset(file.data() + kHead, group);
    const char *const end = file.data() + file.size(); // its own zero follows
    for (; at < end && index > 0; ++at) {
        index -= Ends(at) ? 1 : 0;
    }
    while (at < end && static_cast<unsigned char>(*at) < 0x20) {
        ++at;
    }
    return at < end ? at : nullptr;
}

// A group with names.
struct Kept {
    int group = 0;
    bool all = false;
    std::vector<size_t> names = {}; // which ones, when not all
    std::vector<std::string> theirs = {};

    bool IsName(size_t i) const { return all || std::find(names.begin(), names.end(), i) != names.end(); }
};
std::vector<Kept> g_kept;
std::vector<const char *> g_made; // where a group was put when it was made again: not one of the file's then

void SetNames(const Names &names)
{
    g_kept.clear();
    for (int i = 0; i < names.count; ++i) {
        const NameText &n = names.list[i];
        auto k = std::find_if(g_kept.begin(), g_kept.end(), [&](const Kept &o) { return o.group == n.group; });
        if (k == g_kept.end()) {
            k = g_kept.insert(k, Kept{});
            k->group = n.group;
        }
        if (n.index < 0) {
            k->all = true;
        }
        else {
            k->names.push_back(static_cast<size_t>(n.index));
        }
    }
}

// The group in the game's memory made again, with the English text where one is a name. The game finds a group by its
// offset from its texts, wherever that leads.
void KeepIn(Kept &k, const std::string &english)
{
    char *index = At<char>(g_index);
    const char *const loaded = *At<const char *>(g_text);
    const int group = k.group;
    const std::vector<std::string> ours = Group(english.data() + kHead, english.data() + kTexts,
                                                english.size() - kTexts, group);
    const std::vector<std::string> theirs = std::move(k.theirs);
    const size_t count = Count(english.data() + kHead, group);
    if (count == 0 || Count(index, group) != count || ours.size() < count || theirs.size() < count) {
        core_log("language: group %d has %d of %d texts, not %d: its names stay as they are", group,
                 static_cast<int>(theirs.size()), static_cast<int>(Count(index, group)), static_cast<int>(count));
        return;
    }
    std::string all(1, '\0'); // the game looks at the byte before an empty text
    int changed = 0;
    for (size_t i = 0; i < theirs.size(); ++i) {
        std::string text = theirs[i];
        if (i < count && k.IsName(i)) {
            const char *const found = ours[i].size() > 1 ? nullptr : Found(english, group, static_cast<int>(i));
            text = found ? std::string(found) + '\0' : ours[i];
        }
        all += text;
        changed += text != theirs[i] ? 1 : 0;
    }
    if (changed == 0) {
        return;
    }
    all.append("\0 \0", 3); // a text asked for past the end finds one
    char *kept = new char[all.size()]; // never freed: the game holds pointers into its texts
    std::memcpy(kept, all.data(), all.size());
    const uint32_t offset = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(kept + 1)) -
                            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(loaded));
    std::memcpy(index + 8 * static_cast<size_t>(group), &offset, sizeof(offset));
    g_made.push_back(kept + 1);
    core_log("language: %d text(s) of group %d are names the game looks for: the English ones are used", changed, group);
}

void KeepNow(void *p)
{
    const std::string *english = File(static_cast<const char *>(p));
    if (!english || *At<const char *>(g_text) == nullptr) {
        return;
    }
    // All read before one is moved: a group ends where the next one starts. One that is moved already (the game kept
    // its texts, for it could not read the file) stays.
    const char *index = At<char>(g_index), *text = *At<const char *>(g_text);
    for (Kept &k : g_kept) {
        if (std::find(g_made.begin(), g_made.end(), text + Offset(index, k.group)) != g_made.end()) {
            return;
        }
    }
    for (Kept &k : g_kept) {
        k.theirs = Group(index, text, 0, k.group);
    }
    for (Kept &k : g_kept) {
        KeepIn(k, *english);
    }
}

using Select_fn = void(__cdecl *)(int group, int index);
Select_fn g_select = nullptr;
unsigned long g_selected = 0;

void __cdecl SelectEnglish(int group, int index)
{
    g_select(group, index);
    if (const char *english = Text(group, index)) {
        *At<const char *>(g_selected) = english;
        if (g_taken) {
            g_taken(english);
        }
    }
}

struct Asked {
    int group, index;
    const char *text = nullptr;
};

void TextNow(void *p)
{
    Asked &a = *static_cast<Asked *>(p);
    const std::string *file = File(g_file.c_str());
    if (!file || a.group < 0 || a.group >= static_cast<int>(kGroups) || a.index < 0) {
        return;
    }
    a.text = Found(*file, a.group, a.index);
}

} // namespace

void Attach(const char *file, unsigned long text, unsigned long index, const Names &names, const std::string &base)
{
    SetNames(names);
    g_file = file;
    g_text = text;
    g_index = index;
    g_base = base;
    g_files.clear();
}

const char *Text(int group, int index)
{
    Asked a{group, index};
    if (g_file.empty() || !core::diag::Enabled(g_feature) || !core::diag::Guarded(g_feature, &TextNow, &a)) {
        return nullptr;
    }
    return a.text;
}

void Keep(const char *english)
{
    if (g_text == 0 || !core::diag::Enabled(g_feature)) {
        return;
    }
    if (!core::diag::Guarded(g_feature, &KeepNow, const_cast<char *>(english))) {
        core_log("language: the names among the game's texts stay in the language (an error)");
    }
}

bool AttachName(const core::site::Site &call, unsigned long selected)
{
    core::site::Site here = call;
    here.address += core::site::g_imageShift; // 0 in the game
    if (!core::site::Matches(here) || call.expect[0] != 0xe8) {
        core_log("language: %s at 0x%lx does not match; that name is as the game shows it", call.name,
                 static_cast<unsigned long>(call.address));
        return false;
    }
    BYTE *const at = At<BYTE>(call.address);
    int32_t to = 0;
    std::memcpy(&to, at + 1, sizeof(to));
    const Select_fn select = reinterpret_cast<Select_fn>(at + 5 + to);
    if (g_select && (select != g_select || selected != g_selected)) {
        core_log("language: %s at 0x%lx is not of the same function as the others; that name is as the game shows it",
                 call.name, static_cast<unsigned long>(call.address));
        return false;
    }
    g_select = select;
    g_selected = selected;
    BYTE code[5] = {0xe8};
    const DWORD ours = reinterpret_cast<DWORD>(&SelectEnglish) - reinterpret_cast<DWORD>(at + 5);
    std::memcpy(code + 1, &ours, sizeof(ours));
    if (!core::site::PatchCode(reinterpret_cast<DWORD>(at), code, sizeof(code))) {
        core_log("language: %s could not be changed; that name is as the game shows it", call.name);
        return false;
    }
    return true;
}

} // namespace core::lang::originals
