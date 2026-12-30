// The check of a language for whoever makes it (core/lang/check.h), in the game: when pack.ini has "check = on", it runs once
// after that language was read (at the start, or chosen while playing), in the first frame in which a window of ours could be
// drawn: the fonts are loaded then, so what does not fit can be measured. The game stands still for a moment.
//
// What is measured: every page of the options window and the Hotkeys window, by drawing them with a painter that draws nothing
// (each choice with each of its values), the pause menu's own items, and the messages in the city. The other windows cut a
// text that is too long as well; that is seen while playing. The Credits window breaks its lines itself.
//
// It writes check\report.txt, common.txt and game.txt into the language's folder, and text.txt, mm.txt and eventmsg.txt with the
// game's own texts when the game layer takes those in lines (check\share\: the same without the game's English, which is not to be
// handed on); where that cannot be written (the game under
// Program Files), into the folder of our settings file: language_check\<the language>\. A file to go on with that somebody
// has changed there (its last line tells) is kept as common.old.txt, common.old2.txt and so on. The log says where.
//
// A folder with "check = on" that is no usable language gets a report that says why.
//
// Failure: guarded; the language works as without the check, and it is not tried again.
//
// Threads: the game thread.
#pragma once

#include "core/lang/check.h"
#include "core/lang/pack.h"
#include "core/options/menu.h"
#include "core/options/window.h"

#include <string>
#include <vector>

namespace core::options::language_check {

// The game layer, once. files, texts: valid until the program ends.
void Attach(const core::lang::GameFiles &files, const core::lang::check::GameTexts &texts);

// The pages with every choice at a value of its own, for the pass (gate, other): the rows that others depend on (shownIf) at
// the value numbered gate, the rest at the one numbered other, each counted round its own number of values.
std::vector<Page> AtValues(std::vector<Page> pages, int gate, int other);

// What does not fit in a window's pages, drawn with the widths of real; name: the window's, for Cut::where.
void Measure(Window &w, const std::vector<Page> &pages, const std::string &name, Painter &real,
             std::vector<core::lang::check::Cut> *cuts);

// The offline tests: the game's folder instead of the current one; where our settings file is (nullptr: the real one).
void SetFoldersForTest(const std::string &base, const wchar_t *ours);
// ... and the job itself, as options_host::WhenIdle has it.
bool DueForTest();
void RunForTest(Painter &painter, const MenuLook &pauseLook);

} // namespace core::options::language_check
