// The files of our own save format beside the game's own: see svx_files.h.
#include "core/save/svx_files.h"

#include "core/save/file_names.h"
#include "core/save/replace.h"

#include <windows.h>

#include <cstring>

namespace core::save::svx_files {
namespace {

uint64_t WriteTime(const std::string &path)
{
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(file_names::Real(path).c_str(), GetFileExInfoStandard, &a)) {
        return 0;
    }
    return (static_cast<uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) /
           10000000u; // whole seconds
}

// Calls each(name) for the folder's files, by their own names, until it returns false.
template <typename F> void ForFiles(const std::wstring &folder, F each)
{
    WIN32_FIND_DATAW d{};
    const HANDLE h = FindFirstFileW((folder + L"*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !each(std::wstring(d.cFileName))) {
            break;
        }
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

bool NameEndsWith(const std::wstring &name, const char *tail)
{
    const std::wstring end(tail, tail + std::strlen(tail)); // ASCII
    return name.size() >= end.size() && _wcsicmp(name.c_str() + name.size() - end.size(), end.c_str()) == 0;
}

} // namespace

bool EndsWith(const std::string &s, const char *tail)
{
    const size_t n = std::strlen(tail);
    return s.size() >= n && _stricmp(s.c_str() + s.size() - n, tail) == 0;
}

std::string OursName(const std::string &path, const Pair &ext)
{
    return EndsWith(path, ext.game) ? path.substr(0, path.size() - std::strlen(ext.game)) + ext.ours : path;
}

std::string Stem(const std::string &path, const Pair &ext)
{
    for (const char *e : {ext.game, ext.ours}) {
        if (EndsWith(path, e)) {
            return path.substr(0, path.size() - std::strlen(e));
        }
    }
    return path;
}

bool IsOurs(const std::string &path, const char (&mark)[svx::kMarkSize + 1])
{
    std::vector<unsigned char> start;
    return replace::ReadStart(path, 12, &start) && svx::IsOurs(start.data(), start.size(), mark);
}

bool MayBeOurs(const std::string &path, const char (&mark)[svx::kMarkSize + 1], GamesOwn_fn gamesOwn)
{
    std::vector<unsigned char> start;
    const bool read = replace::ReadStart(path, 12, &start);
    if (read && svx::IsOurs(start.data(), start.size(), mark)) {
        return true;
    }
    if (!(EndsWith(path, kSave) || EndsWith(path, kLinkedCity)) || !replace::Exists(path)) {
        return false;
    }
    uint32_t first = 0;
    if (!read || start.size() < sizeof(first)) {
        return true;
    }
    std::memcpy(&first, start.data(), sizeof(first));
    return !gamesOwn(first);
}

std::string Pick(const std::string &path, const std::string &chosen, const Pair &ext)
{
    if (!chosen.empty() && _stricmp(Stem(chosen, ext).c_str(), Stem(path, ext).c_str()) == 0) {
        return chosen;
    }
    if (EndsWith(path, ext.game)) {
        const std::string ours = OursName(path, ext);
        if (replace::Exists(ours) && (!replace::Exists(path) || WriteTime(ours) >= WriteTime(path))) {
            return ours;
        }
    }
    return path;
}

bool MakeNewer(const std::string &ours, const std::string &games)
{
    if (WriteTime(ours) >= WriteTime(games)) {
        return true;
    }
    WIN32_FILE_ATTRIBUTE_DATA a{};
    const HANDLE h = CreateFileW(file_names::Real(ours).c_str(), FILE_WRITE_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    const bool set = GetFileAttributesExW(file_names::Real(games).c_str(), GetFileExInfoStandard, &a) &&
                     SetFileTime(h, nullptr, nullptr, &a.ftLastWriteTime);
    CloseHandle(h);
    return set;
}

int ExistsEither(const char *path, Exists_fn exists, const Pair &ext)
{
    if (exists(path)) {
        return 1;
    }
    return path && EndsWith(path, ext.game) &&
                   (replace::Exists(OursName(path, ext)) || (file_names::IsStandIn(path) && replace::Exists(path)))
               ? 1
               : 0;
}

void *OpenEither(const char *path, const char *mode, Open_fn open, const Pair &ext)
{
    void *f = open(path, mode);
    if (!f && path && EndsWith(path, ext.game)) {
        const std::string ours = OursName(path, ext);
        if (file_names::IsStandIn(path)) {
            f = replace::Exists(ours) || replace::Exists(path) ? open("NUL", mode) : nullptr;
        }
        else if (replace::Exists(ours)) {
            f = open(ours.c_str(), mode);
        }
    }
    return f;
}

int CompareEither(const char *extension, const char *wanted, const Pair &ext)
{
    const int r = _stricmp(extension, wanted);
    return r != 0 && _stricmp(wanted, ext.game) == 0 && _stricmp(extension, ext.ours) == 0 ? 0 : r;
}

bool AnyWith(const std::string &folder, const char *extension)
{
    bool found = false;
    ForFiles(file_names::Real(folder), [&](const std::wstring &name) {
        found = NameEndsWith(name, extension);
        return !found;
    });
    return found;
}

Removed RemoveOurs(const std::string &folder, const std::vector<const char *> &endings)
{
    Removed r;
    const std::string inside = file_names::WithSeparator(folder);
    if (inside == folder) {
        return r;
    }
    const std::wstring in = file_names::Real(inside);
    ForFiles(in, [&](const std::wstring &name) {
        for (const char *e : endings) {
            if (NameEndsWith(name, e)) {
                (DeleteFileW((in + name).c_str()) ? r.deleted : r.kept) += 1;
                break;
            }
        }
        return true;
    });
    return r;
}

Contents FindGameSave(const GameFormat &format, const unsigned char *data, size_t size, GameSave *out,
                      std::vector<unsigned char> *parent, std::string *why)
{
    size_t end = 0;
    if (!svx::IsOurs(data, size, format.mark)) {
        if (!format.end(data, size, &end, why) || end != size) {
            *why = "the game's own file does not check out (" + (why->empty() ? std::to_string(end) : *why) + ")";
            return Contents::Damaged;
        }
        out->data = data;
        out->size = size;
        out->hasParent = false;
        return Contents::GameSave;
    }
    svx::File f;
    if (svx::Parse(data, size, format.mark, &f, why) != svx::Check::Ok) {
        return Contents::Damaged;
    }
    if (f.header.flags & svx::kStaysLarge) {
        *why = "marked as past the game's counts";
        return Contents::WentPast;
    }
    for (int i = 0; i < 3; ++i) {
        if (f.header.highest[i] >= format.counts[i]) {
            *why = "highest number " + std::to_string(f.header.highest[i]) + " past the game's counts";
            return Contents::WentPast;
        }
    }
    int count = 0, parents = 0;
    for (const svx::SectionView &s : f.sections) {
        if (s.kind == svx::Kind::Records) {
            *why = "extra records";
            return Contents::WentPast;
        }
        if (s.kind == svx::Kind::Blocks) {
            ++count;
            if (s.packing != svx::Packing::Raw || !format.end(s.data, s.size, &end, why) || end != s.size) {
                *why = "the game's blocks do not check out (" + *why + ")";
                return Contents::Damaged;
            }
            out->data = s.data;
            out->size = s.size;
        }
        else if (s.kind == svx::Kind::Parent) {
            ++parents;
            if (parent && !svx::Unpack(s, parent, why)) {
                *why = "parent city: " + *why;
                return Contents::Damaged;
            }
        }
    }
    const bool hasParent = (f.header.flags & svx::kHasParent) != 0;
    if (count != 1 || parents != (hasParent ? 1 : 0)) {
        *why = std::to_string(count) + " sections of the game's blocks, " + std::to_string(parents) + " of a parent city";
        return Contents::Damaged;
    }
    out->hasParent = hasParent;
    return Contents::GameSave;
}

} // namespace core::save::svx_files
