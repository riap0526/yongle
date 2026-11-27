// Offline test of core/ui/dropdown_hit (not the game): the drop-down hit test fixed in place, on code of our own laid
// out as the game's sites are. A stub of executable memory does what the game's hit test does around its call of
// menu_width: mov eax, <the item's text number>; push eax; call menu_width; mov ecx, [..]; add esp, 4 (the caller
// cleans: __cdecl); ret. After Install the call reaches our Width, which answers menu_width(the open menu's group).
// Cases: each site not as expected (nothing changed), the call not going to menu_width, the installed bytes, the open
// menu's group and no open menu, a fault reading the open menu (switched off, the game's bytes back, the game's answer)
// and no second install after it.
#include "core/diag/guard.h"
#include "core/log.h"
#include "core/ui/dropdown_hit.h"
#include "core/ui/game_menu_layout.h"

#include <cstdio>
#include <cstring>

namespace dh = core::ui::dropdown_hit;
using core::site::Site;
using core::site::Var;
using core::ui::game_menu_layout::Menu;

namespace {

int g_failures = 0, g_cases = 0;

void Check(bool ok, const char *what)
{
    ++g_cases;
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++g_failures;
    }
}

int g_lastGroup = -1;
__attribute__((noinline)) int __cdecl FakeMenuWidth(int group)
{
    g_lastGroup = group;
    return 100 + group;
}

DWORD g_openMenu = 0; // the game's variable: the open Menu's address
Menu g_menu{10, 0, 6, 2, nullptr, 7};
DWORD g_dummy = 0;    // the stub's mov ecx, [..]

// The code: stub at +0 (mov eax, imm32), the width call site right after it (+5), the entry's bytes at +0x40, the
// row height's bytes at +0x60.
BYTE *g_code = nullptr;
constexpr int kCall = 5, kEntry = 0x40, kRow = 0x60;
const BYTE kEntryBytes[8] = {0x8b, 0x44, 0x24, 0x08, 0x53, 0x55, 0xbd, 0x01};
const BYTE kRowBytes[8] = {0x83, 0xc7, 0x0f, 0x3b, 0xf8, 0x7f, 0x13, 0x8b};

DWORD At(int offset)
{
    return reinterpret_cast<DWORD>(g_code + offset);
}

void Lay()
{
    BYTE *p = g_code;
    p[0] = 0xb8; // mov eax, imm32 (the item's text number, set by Run)
    std::memset(p + 1, 0, 4);
    BYTE *c = p + kCall;
    c[0] = 0x50; // push eax
    c[1] = 0xe8; // call menu_width
    const DWORD rel = reinterpret_cast<DWORD>(&FakeMenuWidth) - (At(kCall) + 1 + 5);
    std::memcpy(c + 2, &rel, 4);
    c[6] = 0x8b; // mov ecx, [&g_dummy]
    c[7] = 0x0d;
    const DWORD dummy = reinterpret_cast<DWORD>(&g_dummy);
    std::memcpy(c + 8, &dummy, 4);
    c[12] = 0x83; // add esp, 4
    c[13] = 0xc4;
    c[14] = 0x04;
    c[15] = 0xc3; // ret
    std::memcpy(p + kEntry, kEntryBytes, 8);
    std::memcpy(p + kRow, kRowBytes, 8);
}

int Run(int itemText)
{
    std::memcpy(g_code + 1, &itemText, 4);
    FlushInstructionCache(GetCurrentProcess(), g_code, 0x80);
    return reinterpret_cast<int(__cdecl *)()>(g_code)();
}

Site Here(const char *name, DWORD address)
{
    Site s{name, address, {}};
    std::memcpy(s.expect, reinterpret_cast<const void *>(address), 8);
    return s;
}

dh::DropdownGame Game()
{
    return dh::DropdownGame{"test",
                            Here("dropdown_item_at", At(kEntry)),
                            Here("width_call", At(kCall)),
                            Here("row_height", At(kRow)),
                            Here("menu_width", reinterpret_cast<DWORD>(&FakeMenuWidth)),
                            Var<DWORD>{reinterpret_cast<DWORD>(&g_openMenu)}};
}

DWORD CallTargetNow()
{
    int rel = 0;
    std::memcpy(&rel, g_code + kCall + 2, 4);
    return At(kCall) + 1 + 5 + static_cast<DWORD>(rel);
}

} // namespace

int main()
{
    core_log_open(GetModuleHandleW(nullptr), "test_dropdown_hit.log");
    core::diag::InstallExceptionLog();
    g_code = static_cast<BYTE *>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    Lay();
    g_menu.items = nullptr;
    g_openMenu = reinterpret_cast<DWORD>(&g_menu);

    // Before: the stub is the game's: menu_width(the item's text number).
    Check(Run(25) == 125 && g_lastGroup == 25, "the stub calls menu_width with the item's text number");

    // A site not as expected: nothing changed.
    {
        dh::DropdownGame g = Game();
        g.entry.expect[7] ^= 0xff;
        Check(!dh::Install(g) && !dh::Installed(), "entry not as expected: not installed");
        g = Game();
        g.rowHeight.expect[2] = 0x0e;
        Check(!dh::Install(g), "row height's bytes not as expected: not installed");
        g = Game();
        g.menuWidth.expect[0] ^= 0xff;
        Check(!dh::Install(g), "menu_width not as expected: not installed");
        // Bytes as the sites say, but the call does not go to menu_width.
        g = Game();
        g.menuWidth = Here("menu_width", reinterpret_cast<DWORD>(&Run));
        Check(!dh::Install(g), "the call not going to menu_width: not installed");
        // The row's bytes as the code has them, but not add edi, 0x0f.
        g_code[kRow + 2] = 0x10;
        Check(!dh::Install(Game()), "add edi with another height: not installed");
        g_code[kRow + 2] = 0x0f;
        Check(CallTargetNow() == reinterpret_cast<DWORD>(&FakeMenuWidth) && g_code[kRow + 2] == 0x0f,
              "nothing changed by the refused installs");
        Check(Run(25) == 125 && g_lastGroup == 25, "the game's answer after the refused installs");
    }

    // Installed: the call reaches Width, the row's height is 20.
    Check(dh::Install(Game()) && dh::Installed(), "installed");
    Check(CallTargetNow() == reinterpret_cast<DWORD>(&dh::Width), "the call goes to Width");
    Check(g_code[kRow + 2] == 0x14, "the row's height is 0x14");
    Check(Run(25) == 102 && g_lastGroup == 2, "the open menu's group (2), not the item's text number (25)");
    Check(Run(40) == 102 && g_lastGroup == 2, "every item of the menu: the same width");
    g_menu.group = 1;
    Check(Run(3) == 101 && g_lastGroup == 1, "another menu: its group");
    g_openMenu = 0;
    Check(Run(25) == 125 && g_lastGroup == 25, "no open menu: the item's text number, as the game");
    Check(dh::Install(Game()), "a second Install: stays installed");

    // A fault reading the open menu: switched off, the game's bytes back, the game's answer.
    g_openMenu = 0x10; // not readable
    Check(Run(26) == 126 && g_lastGroup == 26, "fault: the game's answer");
    Check(!dh::Installed(), "fault: switched off");
    Check(CallTargetNow() == reinterpret_cast<DWORD>(&FakeMenuWidth) && g_code[kRow + 2] == 0x0f,
          "fault: the game's two places are back");
    g_openMenu = reinterpret_cast<DWORD>(&g_menu);
    Check(Run(25) == 125 && g_lastGroup == 25, "after the fault: the game's own call");
    dh::ResetForTest();
    Check(!dh::Install(Game()) && CallTargetNow() == reinterpret_cast<DWORD>(&FakeMenuWidth),
          "after the fault: not installed again");

    std::printf("%d checks\nRESULT: %s (%d failure(s))\n", g_cases, g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
