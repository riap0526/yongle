// The games' drop-down hit test, fixed in place (Emperor and Zeus have the same code; only the addresses differ).
//
// The game's dropdown_item_at(items, count, x, y) (__cdecl) finds the item under the cursor. It has two faults:
//   - each item's width is menu_width(item's text number): the text number is taken as a text group, so the width is
//     that of some other group's longest text, not the width the drop-down is drawn with (menu_width(the menu's own
//     group)). Items whose numbers name short groups can only be clicked near their left edge;
//   - each row can be clicked over 15 pixels (add edi, 0x0f) of the 20 the rows are apart (every table of both games
//     puts its items 20 pixels apart), so there is a gap between the rows.
// The fix keeps the game's function as it is and changes two places in it: its one call of menu_width goes to Width
// (below), which answers menu_width(the open menu's group), and the row's height becomes 20 (0x14). The width then is
// the drawn width, including our wider menus (the game layers hook menu_width itself).
//
// Nothing here knows a game address: the game layer gives its sites and variables in a DropdownGame (every field
// required). Failure: the sites are checked first and nothing is changed unless all of them are as expected (logged);
// a fault in Width switches the fix off ("drop-down hit test (core/ui/dropdown_hit)"), puts the game's two places
// back and answers as the game would.
#pragma once

#include "core/hook/site.h"

namespace core::ui::dropdown_hit {

struct DropdownGame {
    DropdownGame(const char *logPrefix, core::site::Site entry, core::site::Site widthCall, core::site::Site rowHeight,
                 core::site::Site menuWidth, core::site::Var<DWORD> openMenu)
        : logPrefix(logPrefix), entry(entry), widthCall(widthCall), rowHeight(rowHeight), menuWidth(menuWidth),
          openMenu(openMenu)
    {
    }

    const char *logPrefix;       // the log lines' prefix, e.g. "menus" or "zeus: menus"
    core::site::Site entry;      // dropdown_item_at's first bytes (only checked)
    core::site::Site widthCall;  // inside it: push eax; call menu_width (e8 rel32); the call is redirected to Width
    core::site::Site rowHeight;  // inside it: add edi, 0x0f (83 c7 0f); the 0x0f becomes 0x14
    core::site::Site menuWidth;  // menu_width(group), __cdecl, 1 argument; called by Width through its address
    core::site::Var<DWORD> openMenu; // the open drop-down: the game's address of its Menu (core/ui/game_menu_layout)
};

// Checks the sites and changes the two places. False (logged, nothing changed) when a site is not as expected or
// the code could not be written.
bool Install(const DropdownGame &game);
bool Installed();

// What the redirected call reaches (__cdecl, 1 argument: the item's text number, which the game passed as a group):
// menu_width(the open menu's group). No open menu, or the fix switched off: menu_width(itemText), as the game did.
int __cdecl Width(int itemText);

// Offline tests: forgets the installed game (the switched-off state stays).
void ResetForTest();

} // namespace core::ui::dropdown_hit
