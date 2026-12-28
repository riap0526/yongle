// See layout_table.h.
#include "core/hook/layout_table.h"

#include "core/log.h"

#include <cstring>

namespace core::layout {
namespace {

BYTE *Place(const Row &r) // the number
{
    return core::site::At<BYTE>(r.address) + r.size - r.width;
}

DWORD Read(const Row &r)
{
    DWORD v = 0;
    std::memcpy(&v, Place(r), r.width);
    return v;
}

bool Put(const Row &r, DWORD v)
{
    BYTE bytes[4];
    std::memcpy(bytes, &v, 4);
    return core::site::PatchCode(reinterpret_cast<DWORD>(Place(r)), bytes, r.width);
}

bool Known(const Row &r)
{
    BYTE expect[Row::kMostBytes];
    core::site::Expected(r.address, r.expect, expect, r.size);
    return std::memcmp(core::site::At<const BYTE>(r.address), expect, r.size) == 0;
}

DWORD Mask(int width)
{
    return width == 4 ? 0xffffffffu : (1u << (8 * width)) - 1;
}

int Signed(DWORD v, int width)
{
    return width == 1 ? static_cast<signed char>(v) : width == 2 ? static_cast<short>(v) : static_cast<int>(v);
}

} // namespace

bool Table::Written(int window) const
{
    return window >= 0 && window < static_cast<int>(states_.size()) && states_[window].written;
}

int Table::RowsChanged() const
{
    int n = 0;
    for (const State &s : states_) {
        for (const char c : s.changed) {
            n += c != 0;
        }
    }
    return n;
}

const Row *Table::Wrong() const
{
    for (int w = 0; w < count_; ++w) {
        for (int i = 0; i < windows_[w].count; ++i) {
            const Row &r = windows_[w].rows[i];
            const bool ours = r.is != Row::Is::Number;
            if ((r.width != 1 && r.width != 2 && r.width != 4) || r.size < r.width || r.size > Row::kMostBytes || r.per <= 0 ||
                ours != (r.ours != nullptr) || (ours && (r.width != 4 || r.grow != 0 || r.choose))) {
                return &r;
            }
            for (int v = 0; v <= w; ++v) {
                for (int k = 0; k < (v == w ? i : windows_[v].count); ++k) {
                    const Row &o = windows_[v].rows[k];
                    if (r.address < o.address + o.size && o.address < r.address + r.size) {
                        return &r;
                    }
                }
            }
        }
    }
    return nullptr;
}

void Table::PutBack(int window)
{
    State &s = states_[window];
    s.written = false;
    for (int i = 0; i < windows_[window].count; ++i) {
        if (!s.changed[i]) {
            continue;
        }
        const Row &r = windows_[window].rows[i];
        if (Read(r) != s.now[i]) {
            core_log("layout: %s: 0x%lx is not as we left it; left alone from now on", windows_[window].name,
                     static_cast<unsigned long>(r.address));
            s.lost = true;
            s.changed[i] = 0;
        }
        else if (Put(r, s.before[i])) {
            s.changed[i] = 0;
        }
        else {
            core_log("layout: %s: 0x%lx could not be put back", windows_[window].name, static_cast<unsigned long>(r.address));
            s.lost = true; // still changed: tried again the next time
        }
    }
}

bool Table::Write(int window, const Want &want, const char **why, const Row **where)
{
    const Window &w = windows_[window];
    State &s = states_[window];
    const int d = want.wider && w.wider ? w.wider() : 0;
    for (int i = 0; i < w.count; ++i) {
        const Row &r = w.rows[i];
        *where = &r;
        if (!Known(r)) {
            *why = "does not match";
            return false;
        }
        s.before[i] = Read(r);
        s.now[i] = s.before[i];
        if (r.is != Row::Is::Number) {
            if (want.values) {
                const DWORD to = reinterpret_cast<DWORD>(r.ours);
                s.now[i] = r.is == Row::Is::Jump ? to - (reinterpret_cast<DWORD>(Place(r)) + 4) : to;
            }
            continue;
        }
        const int more = d * r.grow;
        if (more % r.per != 0) {
            *why = "would grow by a part of its unit";
            return false;
        }
        const int value = (!want.values ? Signed(s.before[i], r.width) : r.choose ? r.choose() : r.value) + more / r.per;
        s.now[i] = static_cast<DWORD>(value) & Mask(r.width);
        if (Signed(s.now[i], r.width) != value) {
            *why = "has no room for its number";
            return false;
        }
    }
    for (int i = 0; i < w.count; ++i) {
        if (s.now[i] == s.before[i]) {
            continue;
        }
        if (!Put(w.rows[i], s.now[i])) {
            *why = "cannot be written";
            *where = &w.rows[i];
            PutBack(window);
            return false;
        }
        s.changed[i] = 1;
    }
    s.written = true;
    return true;
}

void Table::MakeStates()
{
    if (!states_.empty()) {
        return;
    }
    states_.resize(count_);
    for (int w = 0; w < count_; ++w) {
        states_[w].before.resize(windows_[w].count);
        states_[w].now.resize(windows_[w].count);
        states_[w].changed.resize(windows_[w].count);
    }
}

void Table::Drop(int window)
{
    MakeStates();
    PutBack(window);
    states_[window].lost = true;
}

void Table::Set(const Want &want)
{
    MakeStates();
    for (int w = 0; w < count_; ++w) {
        PutBack(w);
    }
    if (!want.values && !want.wider) {
        return;
    }
    for (int w = 0; w < count_; ++w) {
        State &s = states_[w];
        const char *why = nullptr;
        const Row *where = nullptr;
        if (!s.lost && !Write(w, want, &why, &where) && !s.told) {
            s.told = true;
            core_log("layout: %s: 0x%lx %s; this window stays as the game has it", windows_[w].name,
                     static_cast<unsigned long>(where->address), why);
        }
    }
}

} // namespace core::layout
