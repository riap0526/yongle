// Unattended runs that do not take the desktop: the background mode of the smoke test's runner, and the input every
// unattended run keeps from the game.
//
// Two environment variables, both set only by the test runner (a player's shortcut or launcher never has either):
// IMPRESSIONS_AUTORUN (the smoke test's script, core/diag/autorun.h) and IMPRESSIONS_BACKGROUND. The second is read
// only when the first is there; its value (trailing spaces dropped: the runner pads every variable of a trace run to
// one length) is "off", "on" (the background mode with the game window cloaked by the desktop window manager) or
// "hidden" (the same with the window never shown, for when cloaking does not work). Any other value refuses the run.
//
// Every unattended run (IMPRESSIONS_AUTORUN set): the keyboard and the mouse keep from the game. Key polls
// (GetAsyncKeyState, GetKeyState) answer "not down", whoever asks (the game, our scrolling, the screenshot keys, the
// middle-button drag), and the window's key and real mouse messages are not passed on, so a person using the computer
// while a run goes cannot change it. The script needs neither (its clicks are sent messages). Each key that was really
// down when it was hidden is counted.
//
// The background mode (also IMPRESSIONS_BACKGROUND=on): the game runs as in front while nobody can see, hear or reach
// it. The game window is made without WS_VISIBLE and never activated, then cloaked; the game is told it is in front
// and not minimized, the messages of losing the focus do not reach it, every sound plays at volume 0, our output
// thread draws no frame (screenshots are still taken), and its title changes (so a copy of the game started by hand
// does not find it). Anything that would let a person see or reach it, or that makes the run unlike a run in front
// (the window activated, the display changed, the renderer's device lost, the window made before all of this was in
// place) is counted as a problem; the trace's end says how many, and the comparison does not use such a run.
//
// Refusal: when a part of the background mode cannot be put in place (the game layer does not support it, a hook is
// missing, the window cannot be cloaked, the master volume is not installed), the game is ended before its window
// is made, with a "background: REFUSED: <why>" line. Going on in front would put a full-screen window in front of the
// person using the computer, play sound and take the keys: unlike every other feature of ours, this one does not fall
// back to the game's own behavior.
//
// Nothing here knows a game; the display, output, sound and trace modules call in.
#pragma once

#include <string>

struct HWND__;

namespace core::diag::background {

enum class How { Off, Cloaked, Hidden };

// From DllMain (kernel32 only): reads both variables. Called again: nothing.
void ReadEnvironment();

// The process was started for an unattended run (IMPRESSIONS_AUTORUN is set): input is kept from the game.
bool Autorun();
// The background mode is on (asked for and not refused).
bool On();
How Mode();

// The deferred start-up, after the settings are read and before any window: refuses the background mode when the
// game layer does not support it, the display back end is not our emulated one, or frames are not drawn on our
// output thread (the cloaked window is drawn by it); otherwise logs "background: on" and switches Windows' power
// throttling of background processes off for this process (only the speed changes, not the result). Nothing when
// the mode is not asked for.
void Start(bool gameSupports, bool emulatedBackend, bool outputThread);

// Ends the game (exit code 3) after logging "background: REFUSED: <why>". Only when the mode is on (nothing
// otherwise; returns then).
void RefuseIfOn(const char *why);

// The master volume is installed (core/sound/master_volume: every sound at volume 0 in the background mode). The
// background mode refuses to make the game window without it.
void NoteSilenced();
bool Silenced();

// The game window (the exe's first top-level window): what "in front" is measured on.
void SetGameWindow(HWND__ *hwnd);
HWND__ *GameWindow();

// What a key poll that was really down and answered "not down" was for (logged and in the trace's end).
enum class Input {
    ExeKeys,      // the exe's own GetAsyncKeyState
    ArrowKeys,    // our polls of the arrow keys (scrolling)
    ShotKeys,     // F11, F12 (our screenshot and report keys)
    MiddleButton, // the middle button (our drag scroll)
    OtherKeys,    // any other key polled by us (modifiers, bindings)
    KeyState,     // GetKeyState, any caller
    KeyMessages,  // key messages of the game window not passed on
    MouseMessages, // real mouse messages of the game window not passed on
    Count
};
// A poll (counted always, for the log: shows whether a kind of input is polled at all) and one that was down.
void NotePoll(Input kind);
void NoteBlocked(Input kind);
long Blocked(Input kind);
// Which kind a key poll is: exe or not, by the key.
Input KindOfPoll(bool fromExe, int vk);

// Problems of a background run (each makes the run unusable for a comparison).
enum class Problem { Activated, DisplayChange, DeviceLost, EarlyWindow, Visible, Count };
void NoteProblem(Problem p, const char *detail);
long Problems();

// The window subclass's decision for one message of the game window. sentByUs: one of our own messages (the
// script's mouse, our display mode's WM_DISPLAYCHANGE / WM_SIZE).
enum class Pass { Deliver, Drop };
struct Decision {
    Pass pass = Pass::Deliver;
    bool lost = false;    // a message of losing the activation or focus, or of being minimized
    bool gained = false;  // a message of being activated or given the focus
    bool problem = false; // counted as a problem (background mode)
    Input blocked = Input::Count; // Drop: the input kept from the game (Count: not input)
};
Decision Classify(unsigned message, unsigned long wparam, long lparam, bool autorun, bool on, bool sentByUs);

// Whether the game window was in front all the time (every unattended run). The window's creation and our
// subclass (inFront: the real foreground window is the game's, not minimized), the trace's first tick, the messages
// of the window (Classify's lost and gained), and its end. Verified: in front at the creation, at the subclass and
// at the first tick (when a trace ran: a run without one has none), never lost, in front at the end.
void NoteCreated(bool inFront);
void NoteAttached(bool inFront);
void NoteMessage(const Decision &d, unsigned message);
void NoteFirstTick();
bool InFront(); // the real foreground window is the game window, not minimized
bool ForegroundVerified();
// One line for the log about the window ("in front all the time" / "never activated" / "lost the focus" ...).
std::string WindowState();

// The trace's end (core/diag/trace): {"window":..., "background_problems":n, "background_blocked":{...},
// "foreground_verified":bool}.
std::string TailJson();
// The log lines at the end of the script: the window's state, the input kept from the game (and in the background
// mode the problems), prefixed "AUTORUN:" or, in the background mode, "background:".
void LogSummary();

// The offline test: the state as given (no environment read), a refusal recorded instead of ending the process,
// the counts cleared.
void SetForTest(bool autorun, How how, void (*refuse)(const char *why));
// The offline test: what InFront answers (1 in front, 0 not, -1 Windows' answer; SetForTest sets -1).
void SetInFrontForTest(int inFront);
// The offline test: ReadEnvironment again from this process's variables (after SetForTest).
void ReadEnvironmentForTest();

} // namespace core::diag::background
