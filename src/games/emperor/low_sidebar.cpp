// The sidebar on a screen lower than the game's own 768 rows.
//
// The game lays the lower half of its 1024 sidebar out with constants: the box (the minimap or the messages) from row
// 458 on and the row of buttons below it, the whole thing ending at 768. The box is the part that can give rows, so on
// a lower screen it is 768 - height rows shorter and the buttons move up by as many. That takes eleven constants, each
// used by the 1024 layout only: the button row's offset (seven copies: the city's fifth button and its four others,
// drawn and clicked; the China map's and the campaign map's), the minimap's height, the message list's height, the row
// of its lower arrow and the lower edge of the box's clickable area. The minimap's clicks and the message list use the
// rectangles left by the drawing and the layout, so they follow by themselves. The panel's picture is
// games/emperor/resolution's (ImageDraw_detour).
#include "games/emperor/low_sidebar.h"

#include "core/display/city_layout.h"
#include "core/log.h"
#include "games/emperor/site.h"

#include <cstring>

namespace emperor::low_sidebar {

namespace {

struct Value {
    const char *name;
    DWORD address; // of the value itself
    int size;      // 4: an immediate in the code; 2: a short in a button table
    int own;       // the game's value, at 768 rows
};
const Value kValues[] = {
    {"the fifth button, clicked", 0x53b1e7, 4, 167},
    {"the fifth button, drawn", 0x53b2d1, 4, 167},
    {"the four buttons, drawn", 0x53b611, 4, 167},
    {"the four buttons, clicked", 0x53b641, 4, 167},
    {"the China map's buttons, drawn", 0x5b85eb, 4, 167},
    {"the China map's buttons, clicked", 0x489d86, 4, 167},
    {"the campaign map's buttons", 0x42fc4b, 4, 167},
    {"the minimap's height", 0x53c28e, 4, 270},
    {"the message list's height less 104", 0x449291, 4, 166},
    {"the message list's lower arrow", 0x81b6ee, 2, 260},
    {"the box's lower edge", 0x855702, 2, 692},
};

bool g_attached = false;
int g_cut = 0;

int Read(const Value &v)
{
    const void *p = reinterpret_cast<const void *>(v.address + g_imageShift);
    if (v.size == 2) {
        short s;
        std::memcpy(&s, p, 2);
        return s;
    }
    int i;
    std::memcpy(&i, p, 4);
    return i;
}

bool Write(const Value &v, int value)
{
    BYTE bytes[4];
    std::memcpy(bytes, &value, 4); // little endian: a short is the first two bytes
    return PatchCode(v.address + g_imageShift, bytes, static_cast<size_t>(v.size));
}

} // namespace

bool Attach()
{
    g_attached = false;
    g_cut = 0;
    for (const Value &v : kValues) {
        const int now = Read(v);
        if (now != v.own) {
            core_log("low sidebar: %s at 0x%lx is %d, not %d; no screens of less than %d rows", v.name, v.address, now,
                     v.own, core::display::kSidebarRows);
            return false;
        }
    }
    g_attached = true;
    return true;
}

bool Set(int cut)
{
    if (cut == g_cut) {
        return true;
    }
    if (!g_attached) {
        return false;
    }
    if (cut == 0) {
        // Back to the game's: each that is as it was left, also when another one is not.
        const char *kept = nullptr;
        for (const Value &v : kValues) {
            if (Read(v) != v.own - g_cut || !Write(v, v.own)) {
                kept = v.name;
            }
        }
        g_cut = 0;
        core_log("low sidebar: laid out for %d rows again%s%s", core::display::kSidebarRows,
                 kept ? "; not as it was left and not changed: " : "", kept ? kept : "");
        return kept == nullptr;
    }
    // All of them checked before any is written.
    const char *failed = nullptr;
    for (const Value &v : kValues) {
        if (!failed && Read(v) != v.own - g_cut) {
            failed = v.name;
        }
    }
    if (failed) {
        core_log("low sidebar: %s is not as it was left; nothing changed", failed);
        return false;
    }
    for (const Value &v : kValues) {
        if (!failed && !Write(v, v.own - cut)) {
            failed = v.name;
        }
    }
    if (failed) {
        for (const Value &v : kValues) {
            Write(v, v.own);
        }
        g_cut = 0;
        core_log("low sidebar: %s could not be changed; laid out for %d rows again", failed, core::display::kSidebarRows);
        return false;
    }
    g_cut = cut;
    core_log("low sidebar: the box is %d rows shorter than at %d rows", cut, core::display::kSidebarRows);
    return true;
}

int Cut()
{
    return g_cut;
}

} // namespace emperor::low_sidebar
