// Typing with a Windows input method (Chinese, Japanese, Korean) into a text box of ours in the game window.
//
// The games' windows are ANSI windows: what an input method makes arrives there as WM_CHARs of the bytes of the keyboard
// layout's code page, so a letter comes in halves, or as "?" where the code page has none. So the text is taken from the
// input method itself, as UTF-16 (WM_IME_COMPOSITION). The text still being composed goes to the box, which draws it;
// Windows shows the list of candidates, beside the box.
//
// Everywhere else in the game the input method is switched off for the window: a key pressed in the city is the game's
// key then, whatever input method is chosen, and none starts a composition. Without a box that can ever take text
// (Wanted::Never), and after an error here, it is as Windows has it. Typing without an input method does not come through
// here at all.
//
// imm32.dll is loaded at run time; without it nothing changes.
//
// Threads: the game window's.
#pragma once

#include <windows.h>

#include <imm.h>

#include <cstddef>
#include <string>

namespace core::input::ime {

enum class Wanted { Never, No, Yes }; // no box can take text in this run; not now; one does now

// The box that takes the text.
struct Box {
    Wanted (*wanted)() = nullptr;
    // The text being composed, not yet part of the box's ("" none any more), and where its cursor is in it.
    void (*composing)(const std::wstring &text, size_t cursor) = nullptr;
    bool (*typed)(const std::wstring &text) = nullptr; // finished text; true: the box took all of it
    // Whether a click there (left button) finishes the text being composed; else it is dropped.
    bool (*finishes)(int x, int y) = nullptr;
    // Where the text being composed starts: as tall as the box, so that the candidates do not cover it. false: not known.
    bool (*place)(RECT *where) = nullptr;
};

// Every frame, and before a message is handled: the input method on or off for the window, as the box wants it now. A
// composition still going on when the box goes is dropped.
void Sync(HWND hwnd, const Box &box);

// A message of the game window. true: handled here, *result is the answer; false: it goes on as before (every message
// that is not an input method's, and all of them while the box takes no text).
bool Message(HWND hwnd, UINT m, WPARAM w, LPARAM l, const Box &box, LRESULT *result);

// Before a mouse button's press (in the box's coordinates) goes to the box: the composition is finished (the left button,
// where the box says so) or dropped. true: the press must not act, because the box does not hold what the player saw in
// it (not finished, other text than was shown, not all of it taken, an error).
bool BeforeClick(HWND hwnd, const Box &box, bool left, int x, int y);

// Windows' functions, for the offline test's own.
struct Api {
    HIMC(WINAPI *getContext)(HWND);
    BOOL(WINAPI *releaseContext)(HWND, HIMC);
    BOOL(WINAPI *associate)(HWND, HIMC, DWORD); // ImmAssociateContextEx
    LONG(WINAPI *compositionString)(HIMC, DWORD, LPVOID, DWORD);
    BOOL(WINAPI *notify)(HIMC, DWORD, DWORD, DWORD);
    BOOL(WINAPI *setCompositionWindow)(HIMC, LPCOMPOSITIONFORM);
    BOOL(WINAPI *setCandidateWindow)(HIMC, LPCANDIDATEFORM);
    LRESULT(WINAPI *defWindowProc)(HWND, UINT, WPARAM, LPARAM);
};
// The state as at the start; nullptr: Windows' own functions again. missing: as if imm32.dll were not there.
void ResetForTest(const Api *api, bool missing = false);

} // namespace core::input::ime
