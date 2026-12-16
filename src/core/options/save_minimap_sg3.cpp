#include "core/options/save_minimap_sg3.h"

#include "core/log.h"

namespace core::options::save_minimap {
namespace {

// A picture as the game shows it: the game widens the pack's 5-bit green to 6 bits with a plain shift, so the lowest
// green bit is always clear on its screen (Sg3Pack copies the top bit down).
bool Decode(const core::assets::Sg3Pack &pack, int index, std::vector<uint16_t> *px, int *w, int *h)
{
    if (!pack.Size(index, w, h) || !pack.Decode565(index, kTransparent, px)) {
        return false;
    }
    for (uint16_t &v : *px) {
        v = static_cast<uint16_t>(v & ~0x20);
    }
    return true;
}

} // namespace

bool ReadGroupPicture(const std::wstring &path, int headerGroup, std::vector<uint16_t> *px, int *w, int *h)
{
    core::assets::Sg3Pack pack;
    if (!pack.Open(path.c_str())) {
        return false;
    }
    const int index = pack.GroupFirst(headerGroup);
    if (index < 0 || !Decode(pack, index, px, w, h)) {
        core_log("save preview: group %d of %ls not read", headerGroup, path.c_str());
        return false;
    }
    return true;
}

Sg3Art::Opened *Sg3Art::Pack(int number)
{
    auto it = packs_.find(number);
    if (it != packs_.end()) {
        return it->second.get();
    }
    const std::wstring *path = number == setup_.typePack ? &setup_.pack : nullptr;
    for (const Sg3Setup::Pack &o : setup_.others) {
        if (o.number == number) {
            path = &o.path;
        }
    }
    if (!path) {
        return nullptr;
    }
    auto opened = std::make_unique<Opened>();
    opened->ok = opened->pack.Open(path->c_str());
    return packs_.emplace(number, std::move(opened)).first->second.get();
}

bool Sg3Art::Open()
{
    Opened *p = Pack(setup_.typePack);
    return p && p->ok;
}

bool Sg3Art::At(int number, Opened &pack, int index, Picture *out)
{
    if (!pack.ok || index < 0 || index >= pack.pack.Count()) {
        return false;
    }
    const auto key = std::make_pair(number, index);
    auto it = images_.find(key);
    if (it == images_.end()) {
        Image im;
        if (!Decode(pack.pack, index, &im.px, &im.w, &im.h)) {
            im.px.clear();
        }
        it = images_.emplace(key, std::move(im)).first;
    }
    if (it->second.px.empty()) {
        return false;
    }
    out->px = it->second.px.data();
    out->w = it->second.w;
    out->h = it->second.h;
    return true;
}

bool Sg3Art::Group(int group, int add, Picture *out)
{
    const int number = group >= 0x200 ? group >> 9 : setup_.typePack;
    Opened *p = Pack(number);
    if (!p || !p->ok) {
        return false;
    }
    const int first = p->pack.GroupFirst((group & 0x1ff) + setup_.groupShift);
    return first >= 0 && At(number, *p, first + add, out);
}

Art::Found Sg3Art::Building(int type, int add, unsigned gameFlags, Picture *out)
{
    if (type < 0 || static_cast<size_t>(type) >= setup_.types.size()) {
        return Found::None;
    }
    uint32_t v = setup_.types[static_cast<size_t>(type)];
    for (const Sg3Setup::Swap &s : setup_.swaps) {
        if ((gameFlags & s.flag) && v == s.from) {
            v = s.to;
            break;
        }
    }
    if (v < 1 || v >= 0x80000000u) {
        return Found::None;
    }
    const int number = static_cast<int>(v >> 9);
    Opened *p = Pack(number);
    if (!p) {
        return Found::Elsewhere;
    }
    *out = Picture{};
    if (p->ok) {
        const int first = p->pack.GroupFirst(static_cast<int>(v & 0x1ff));
        if (first >= 0) {
            At(number, *p, first + add, out);
        }
    }
    return Found::Picture; // a picture the pack does not have: nothing drawn, as the game draws nothing either
}

} // namespace core::options::save_minimap
