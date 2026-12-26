// What the game's code sets after a read without looking at whether it read anything (0x401aa8..0x401bfc,
// 0x51686c..0x5168c1): the screen, the sidebar's open dialog, the map editor's mode, the tutorial's number and group
// (0x408de0 sets both to -1). Taken before the read and put back when our reader refused the file: the game goes on to
// the city as if it had read it. Emperor.exe 1.0.1.0 (SHA256 6373328b...53c0e).
#pragma once

namespace emperor {

struct BeforeRead {
    BeforeRead();
    void PutBack() const;

    unsigned char screen;
    char sidebarDialog;
    int editor, number, group;
};

} // namespace emperor
