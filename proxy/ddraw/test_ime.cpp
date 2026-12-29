// Offline test of core/input/ime (no DLL, no game): what an input method sends the game window, on a fake of Windows'
// functions that sends its messages back before a call returns, as Windows does; the box is the real save window's
// (core/options/save_window) with a fake painter. What the module does not take reaches "the game" here, which makes a
// finished text into the bytes of the code page, as Windows does for the games' ANSI windows.
#include "core/diag/guard.h"
#include "core/input/ime.h"
#include "core/options/save_window.h"
#include "core/save/file_names.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace co = core::options;
namespace ime = core::input::ime;
namespace sf = core::options::save_files;

namespace {

int g_failures = 0;
void Check(bool ok, const char *what)
{
    std::printf("%-96s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += ok ? 0 : 1;
}

int g_letterWidth = 10;

class FakePainter : public co::Painter {
public:
    std::string box; // the text in the box
    int selX = 0, selW = 0, selections = 0, caretX = 0;
    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void TipBox(int, int, int, int) override {}
    void Text(const char *, int, int, co::Font) override {}
    int TextWidth(const char *t, co::Font) override { return 7 * static_cast<int>(std::strlen(t)); }
    void NameText(const std::string &name, const std::string &whole, int, int y, co::Font) override
    {
        if (y < co::SaveWindow::kY + 90) { // above the list
            box = name;
            part = name != whole;
        }
    }
    int NameTextWidth(const std::string &name, const std::string &, co::Font) override
    {
        return g_letterWidth * static_cast<int>(core::save::file_names::FromAnsi(name, CP_UTF8).size());
    }
    void Caret(int x, int, co::Font) override { caretX = x; }
    void Selection(int x, int, int w, int) override
    {
        ++selections;
        selX = x;
        selW = w;
    }
    bool part = false;
};

// ---------------------------------------------------------------------------------------------------------------
// The box

co::SaveWindow g_window;
ime::Wanted g_wanted = ime::Wanted::No;
bool g_fault = false, g_badPlace = false;
int g_composings = 0;

const ime::Box kBox{[] { return g_wanted; },
                    [](const std::wstring &text, size_t cursor) {
                        ++g_composings;
                        g_window.Compose(text, cursor);
                    },
                    [](const std::wstring &text) {
                        if (g_fault) {
                            *static_cast<volatile int *>(nullptr) = 1;
                        }
                        return g_window.Type(text);
                    },
                    [](int x, int y) { return g_window.ClickFinishes(x, y); },
                    [](RECT *r) {
                        if (g_badPlace) {
                            *static_cast<volatile int *>(nullptr) = 1;
                        }
                        const co::SaveWindow::BoxPlace b = g_window.TextPlace();
                        *r = RECT{100 + b.x, 200 + b.y, 101 + b.x, 200 + b.y + b.h};
                        return true;
                    }};

// ---------------------------------------------------------------------------------------------------------------
// Windows and its input method

HWND g_hwnd = nullptr;
const HIMC kContext = reinterpret_cast<HIMC>(0x1234);
bool g_there = true;           // the window has a context
std::wstring g_comp, g_result; // what the input method holds
LONG g_cursor = 0;
enum class Complete { All, Nothing, EndOnly, Other } g_complete; // what CPS_COMPLETE does
bool g_going = false;      // a composition is going on
int g_held = 0;            // contexts got and not released
std::vector<DWORD> g_flags; // of ImmAssociateContextEx
int g_cancels = 0, g_completes = 0;
POINT g_compAt{}, g_candAt{};
RECT g_candNot{};
LPARAM g_setContext = 0;
int g_toGame = 0;       // messages the game had
std::string g_bytes;    // WM_CHARs it had, made of a finished text

LRESULT Send(UINT m, WPARAM w, LPARAM l)
{
    LRESULT r = 77;
    if (ime::Message(g_hwnd, m, w, l, kBox, &r)) {
        return r;
    }
    ++g_toGame;
    if (m == WM_IME_COMPOSITION && (l & GCS_RESULTSTR)) {
        char b[256];
        const int n = WideCharToMultiByte(950, 0, g_result.data(), static_cast<int>(g_result.size()), b, sizeof b, nullptr, nullptr);
        g_bytes.append(b, static_cast<size_t>(n));
    }
    return 0;
}

HIMC WINAPI GetContext(HWND)
{
    if (!g_there) {
        return nullptr;
    }
    ++g_held;
    return kContext;
}
BOOL WINAPI ReleaseContext(HWND, HIMC)
{
    --g_held;
    return TRUE;
}
BOOL WINAPI Associate(HWND, HIMC, DWORD flags)
{
    g_flags.push_back(flags);
    Send(WM_IME_SETCONTEXT, 0, ISC_SHOWUIALL);
    g_there = flags == IACE_DEFAULT;
    Send(WM_IME_SETCONTEXT, 1, ISC_SHOWUIALL);
    return TRUE;
}
LONG WINAPI CompositionString(HIMC, DWORD what, LPVOID to, DWORD size)
{
    if (what == GCS_CURSORPOS) {
        return g_cursor;
    }
    const std::wstring &s = what == GCS_RESULTSTR ? g_result : g_comp;
    const DWORD bytes = static_cast<DWORD>(s.size() * sizeof(wchar_t));
    if (to) {
        std::memcpy(to, s.data(), bytes < size ? bytes : size);
    }
    return static_cast<LONG>(bytes);
}
void End()
{
    g_going = false;
    g_comp.clear();
    Send(WM_IME_ENDCOMPOSITION, 0, 0);
}
BOOL WINAPI Notify(HIMC, DWORD, DWORD what, DWORD)
{
    ++(what == CPS_CANCEL ? g_cancels : g_completes);
    if (!g_going || (g_complete == Complete::Nothing && what == CPS_COMPLETE)) {
        return FALSE;
    }
    if (what == CPS_CANCEL) {
        g_comp.clear();
        Send(WM_IME_COMPOSITION, 0, 0);
    }
    else if (g_complete != Complete::EndOnly) {
        g_result = g_complete == Complete::Other ? g_comp.substr(1) : g_comp;
        g_comp.clear();
        Send(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
    }
    End();
    return TRUE;
}
BOOL WINAPI SetCompositionWindowAt(HIMC, LPCOMPOSITIONFORM f)
{
    g_compAt = f->ptCurrentPos;
    return TRUE;
}
BOOL WINAPI SetCandidateWindowAt(HIMC, LPCANDIDATEFORM f)
{
    g_candAt = f->ptCurrentPos;
    g_candNot = f->rcArea;
    return TRUE;
}
LRESULT WINAPI DefProc(HWND, UINT m, WPARAM, LPARAM l)
{
    if (m == WM_IME_SETCONTEXT) {
        g_setContext = l;
    }
    return 5;
}
const ime::Api kApi{&GetContext, &ReleaseContext, &Associate, &CompositionString, &Notify, &SetCompositionWindowAt,
                    &SetCandidateWindowAt, &DefProc};

// The player composes text (its cursor at the end), and chooses it.
void Compose(const std::wstring &text, LONG cursor = -1)
{
    if (!g_going) {
        g_going = true;
        Send(WM_IME_STARTCOMPOSITION, 0, 0);
    }
    g_comp = text;
    g_cursor = cursor < 0 ? static_cast<LONG>(text.size()) : cursor;
    Send(WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_CURSORPOS);
}
void Choose(const std::wstring &text)
{
    g_result = text;
    g_comp.clear();
    Send(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
    End();
}

sf::Entry File(const std::wstring &name)
{
    sf::Entry e;
    e.real = name + L".svx";
    e.shownName = core::save::file_names::Utf8(name);
    e.shownFile = e.shownName + ".svx";
    e.gameName = "file-0123abcd";
    e.gameFile = e.gameName + ".svx";
    e.openable = true;
    return e;
}

void Reset(co::SaveMode mode, const std::string &name, const ime::Api *api = &kApi, bool missing = false)
{
    ime::ResetForTest(api, missing);
    g_there = true;
    g_going = g_fault = false;
    g_complete = Complete::All;
    g_comp.clear();
    g_flags.clear();
    g_bytes.clear();
    g_held = g_cancels = g_completes = g_toGame = g_composings = 0;
    g_window = co::SaveWindow();
    g_window.SetNameRules(sf::ExtraLetters{}, 950, 50, 200);
    g_window.Open(mode, {File(L"\u9577\u5b89"), File(L"\u6d1b\u967d")}, sf::Order::Name, name);
    g_wanted = ime::Wanted::Yes;
    ime::Sync(g_hwnd, kBox);
}

std::wstring Box()
{
    return core::save::file_names::FromAnsi(g_window.BoxText(), CP_UTF8);
}

const std::wstring kName = L"\u9577\u5b89\u4e00\u865f"; // its bytes in 950 have a 'w' among them

void Texts()
{
    Reset(co::SaveMode::Save, "");
    Compose(L"\u3114");
    Compose(L"\u3114\u3124");
    FakePainter p;
    g_window.Draw(p, 0);
    Check(Box().empty() && p.box == "\xe3\x84\x94\xe3\x84\xa4" && p.selections == 1, "composed text: shown in the box, highlighted, not its text yet");
    g_window.Key(0x0d, false);
    Check(g_window.Take().kind == co::SaveRequest::None, "composed text: no name to save under yet");
    Compose(kName);
    Choose(kName);
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(Box() == kName && p.selections == 0 && g_window.Caret() == 4, "chosen: the whole text in the box, once");
    Check(g_toGame == 1 && g_bytes.empty(), "chosen: none of it to the game but the composition's end");
    Check(g_held == 0, "every context is given back");
    g_window.Key(0x0d, false);
    const co::SaveRequest r = g_window.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.shown == core::save::file_names::Utf8(kName), "Enter saves under it");

    Reset(co::SaveMode::Save, "ab");
    g_window.Key(0x25, false); // Left: between them
    Compose(L"\u9577\u5b89", 1);
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(p.box == "a\xe9\x95\xb7\xe5\xae\x89" "b" && p.selW == 22 && p.caretX == p.selX + 1 + 10 + 1,
          "in the middle: composed text between the letters, the cursor where the input method has it");
    Choose(L"\u9577\u5b89");
    Check(Box() == L"a\u9577\u5b89b" && g_window.Caret() == 3, "in the middle: chosen there");
    g_window.Key('A', true);
    Compose(L"\u4e00\xd83c");
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(p.box == "\xe4\xb8\x80" && p.selections == 1, "selected text: gone when something is composed; half a character not drawn");
    Choose(L"\u4e00");
    Check(Box() == L"\u4e00", "selected text: replaced");
    Compose(L"\u4e8c\u4e09");
    g_cursor = 1; // the player goes back in it: the cursor alone
    Send(WM_IME_COMPOSITION, 0, GCS_CURSORPOS);
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(p.caretX == p.selX + 1 + 10 + 1 && p.box == "\xe4\xb8\x80\xe4\xba\x8c\xe4\xb8\x89", "composed text: the cursor alone moves");
    g_cursor = 0;
    Send(WM_IME_COMPOSITION, 0, GCS_COMPSTR);
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(p.caretX == p.selX + 1 + 20 + 1, "composed text: without a cursor of its own, at the end");
    g_comp.clear();
    Send(WM_IME_COMPOSITION, 0, 0); // Esc
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(p.box == "\xe4\xb8\x80" && p.selections == 0, "dropped by the player: gone from the box at once");
    End();
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(Box() == L"\u4e00" && p.box == "\xe4\xb8\x80", "dropped by the player: the text as it was");

    // One message with the end of one text and the start of the next (Korean; a sentence in Chinese).
    g_going = true;
    Send(WM_IME_STARTCOMPOSITION, 0, 0);
    g_result = L"\ud55c";
    g_comp = L"\uad6d";
    g_cursor = 1;
    Send(WM_IME_COMPOSITION, 0, GCS_RESULTSTR | GCS_COMPSTR | GCS_CURSORPOS);
    p = FakePainter();
    g_window.Draw(p, 0);
    Check(Box() == L"\u4e00\ud55c" && p.box == "\xe4\xb8\x80\xed\x95\x9c\xea\xb5\xad", "finished and composed in one message: in that order");
    Choose(L"\uad6d");
    Check(Box() == L"\u4e00\ud55c\uad6d", "... then the rest");
    Compose(L"\u9577");
    End(); // the end first, as some send it
    g_result = L"\u9577";
    Send(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
    Check(Box() == L"\u4e00\ud55c\uad6d\u9577", "the end before the finished text: it comes all the same");
    g_toGame = 0;
    Send(WM_IME_CHAR, '2', 0);
    Check(Box() == L"\u4e00\ud55c\uad6d\u9577" L"2" && g_toGame == 0, "text by WM_IME_CHAR alone: taken too");
}

void Letters()
{
    Reset(co::SaveMode::Save, "");
    Compose(L"x");
    Choose(L"\u9577/\\:*?\"<>|.\t\u5b89 A1\U0001f3db\ufe0f\u200b\ue000\ufffd\u202e\u2003\u3164\xd83c");
    Check(Box() == L"\u9577\u5b89 A1\U0001f3db", "letters: what no file name has, what does not show and halves are left out");
    Compose(L"x");
    Choose(std::wstring(60, L'\u9577'));
    Check(g_window.Caret() == 50 && Box().size() == 51, "letters: as many as the box takes, whole ones");
    Reset(co::SaveMode::Save, "");
    Compose(L"x");
    Choose(L" \u3000\u9577\u3000\u5b89");
    Check(Box() == L"\u9577\u3000\u5b89", "letters: no name starts with a space, wide or not");
    g_window.SetNameRules(sf::ExtraLetters{}, 950, 50, 0);
    g_window.Open(co::SaveMode::Save, {}, sf::Order::Name, "");
    Compose(L"x");
    Choose(L"\u9577ab");
    Check(Box() == L"ab", "letters: only the keyboard's where the game must have the name itself");
    g_window.Open(co::SaveMode::Load, {File(L"\u9577\u5b89"), File(L"\u6d1b\u967d")}, sf::Order::Name, "");
    Compose(L"x");
    Check(g_window.RowCount() == 2, "search: composed text does not filter yet");
    Choose(L"\u5b89");
    Check(Box() == L"\u5b89" && g_window.RowCount() == 1 && g_window.Row(0).real == L"\u9577\u5b89.svx", "search: the files that hold it");
}

void Long()
{
    Reset(co::SaveMode::Load, "");
    Compose(L"x");
    Choose(std::wstring(40, L'\u9577'));
    Compose(L"\u5b89\u5b89");
    FakePainter p;
    g_window.Draw(p, 0);
    const int right = co::SaveWindow::kX + 24 + 364;
    Check(p.part && p.box.ends_with("\xe5\xae\x89\xe5\xae\x89") && p.caretX < right && p.selX + p.selW <= right &&
              g_window.TextPlace().x == p.selX + 1,
          "longer than the box: its end in view, with the composed text and the cursor");
}

// A press at the place, as virtual_display hands it on. false: it does not act.
bool Press(int x, int y, bool left = true)
{
    if (ime::BeforeClick(g_hwnd, kBox, left, x, y)) {
        return false;
    }
    left ? g_window.MouseDown(x, y, 0) : g_window.RightClick();
    return true;
}

void Clicks()
{
    const int row = co::SaveWindow::kY + 92 + 8 + 10, rowX = co::SaveWindow::kX + 60, boxY = co::SaveWindow::kY + 60,
              buttonY = co::SaveWindow::kY + co::SaveWindow::kH - 30, actionX = co::SaveWindow::kX + co::SaveWindow::kW - 24 - 96 - 60;
    FakePainter p;
    Reset(co::SaveMode::Save, "");
    g_window.Draw(p, 0);
    Check(Press(rowX, boxY) && g_completes == 0, "a click without composed text: nothing");
    g_window.MouseUp(rowX, boxY);
    Compose(L"\u9577\u5b89");
    Check(Press(rowX, boxY) && Box() == L"\u9577\u5b89" && g_completes == 1, "a click: the composed text is finished first");
    g_window.MouseUp(rowX, boxY);
    Compose(L"\u4e00");
    Check(Press(rowX, boxY, false) && Box() == L"\u9577\u5b89" && g_cancels == 1, "a right click: dropped");
    Check(g_held == 0, "clicks: every context is given back");

    // Save with the button: only under the name the player saw.
    const auto save = [&](const std::wstring &before, const std::wstring &composed, Complete complete, bool fault) {
        Reset(co::SaveMode::Save, core::save::file_names::Utf8(before));
        g_window.Draw(p, 0);
        g_window.Key(0x23, false); // End
        Compose(composed);
        g_complete = complete;
        g_fault = fault;
        const bool acts = Press(actionX, buttonY);
        g_window.MouseUp(actionX, buttonY);
        g_fault = false;
        const co::SaveRequest r = g_window.Take();
        return acts && r.kind == co::SaveRequest::Confirm ? r.shown : acts ? "?" : r.kind == co::SaveRequest::None && !g_going ? "" : "!";
    };
    const std::wstring two = L"\u9577\u5b89";
    Check(save(L"Athens", two, Complete::All, false) == "Athens" + core::save::file_names::Utf8(two), "Save with composed text: under the whole name");
    Check(save(L"Athens", two, Complete::Nothing, false).empty() && Box() == L"Athens", "... it cannot be finished: dropped, the click does nothing");
    g_window.MouseDown(actionX, buttonY, 0);
    g_window.MouseUp(actionX, buttonY);
    Check(g_window.Take().shown == "Athens", "... the next one saves, under the name now seen");
    Check(save(L"Athens", two, Complete::EndOnly, false).empty() && Box() == L"Athens", "... it ends without its text: the click does nothing");
    Check(save(L"Athens", two, Complete::Other, false).empty() && Box() == L"Athens\u5b89", "... it ends with another text: the click does nothing");
    Check(save(std::wstring(49, L'a'), two, Complete::All, false).empty() && g_window.Caret() == 50, "... the box takes a part of it: the click does nothing");
    Check(save(L"Athens", two, Complete::All, true).empty() && Box() == L"Athens" && g_flags.back() == IACE_DEFAULT, "... an error in it: the click does nothing");

    // Which clicks finish it: never one that would act on another file than the one seen when the list changes.
    Reset(co::SaveMode::Save, "");
    g_window.Draw(p, 0);
    Check(g_window.ClickFinishes(rowX, boxY) && g_window.ClickFinishes(actionX, buttonY) && !g_window.ClickFinishes(rowX, row),
          "Save: a click on the box or on Save finishes it, one on a file does not");
    Reset(co::SaveMode::Load, "");
    g_window.Draw(p, 0);
    Check(g_window.ClickFinishes(rowX, boxY) && !g_window.ClickFinishes(actionX, buttonY) && !g_window.ClickFinishes(rowX, row),
          "Load: a click on the box alone does");
    const std::wstring seen = g_window.SelectedEntry()->real, other = L"\u9577\u5b89.svx";
    Compose(L"\u9577"); // the other file's: as the filter it would select that one
    const bool acts = Press(actionX, buttonY);
    g_going = true;
    Choose(L"\u9577"); // the input method gives it all the same, before the button is let go
    g_window.MouseUp(actionX, buttonY);
    const co::SaveRequest r = g_window.Take();
    Check(acts && seen != other && r.kind == co::SaveRequest::Confirm && r.real == seen, "Load with composed text left: the file that was selected");
    Compose(L"\u9577");
    Choose(L"\u9577");
    Check(g_window.SelectedEntry()->real == other, "... which is another one than the text finds");
}

void OnAndOff()
{
    Reset(co::SaveMode::Save, "");
    Check(g_flags == std::vector<DWORD>{IACE_DEFAULT}, "the box there: the input method on, once");
    ime::Sync(g_hwnd, kBox);
    Check(g_flags.size() == 1, "... not again every frame");
    Check(g_setContext == static_cast<LPARAM>(ISC_SHOWUIALL & ~ISC_SHOWUICOMPOSITIONWINDOW), "Windows' own window for composed text stays closed");
    Compose(L"\u9577");
    g_toGame = 0;
    Send(WM_IME_SETCONTEXT, 0, ISC_SHOWUIALL); // to another program
    Check(g_toGame == 1, "another program: only the composition's end goes on");
    Check(!g_going && g_cancels == 1 && Box().empty() && g_flags.size() == 1, "another program: composed text dropped");
    Send(WM_IME_SETCONTEXT, 1, ISC_SHOWUIALL);
    Compose(kName);
    Choose(kName);
    Check(Box() == kName, "... and back: typing goes on");

    // The box goes in the middle of a composition: before the next frame, messages still come.
    Compose(L"\u9577");
    g_wanted = ime::Wanted::No;
    g_toGame = 0;
    g_result = L"\u9577";
    Send(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
    Check(g_flags == std::vector<DWORD>({IACE_DEFAULT, 0}) && g_cancels == 2 && g_bytes.empty() && Box() == kName,
          "the box gone: off, the composition dropped, nothing of it to the game");
    ime::Sync(g_hwnd, kBox);
    Check(g_flags.size() == 2 && g_held == 0, "... off once");
    g_toGame = 0;
    Check(Send(WM_IME_NOTIFY, IMN_SETOPENSTATUS, 0) == 0 && g_toGame == 1, "off: the game's messages as before");
    g_wanted = ime::Wanted::Yes;
    ime::Sync(g_hwnd, kBox);
    Compose(L"\u4e00");
    g_wanted = ime::Wanted::No;
    ime::Sync(g_hwnd, kBox);
    Check(!g_going && g_bytes.empty() && g_flags.size() == 4, "the box gone at a frame: the same");
    g_wanted = ime::Wanted::Never;
    ime::Sync(g_hwnd, kBox);
    Check(g_flags.back() == IACE_DEFAULT && g_flags.size() == 5, "no box can take text any more: as Windows has it");
    ime::Sync(g_hwnd, kBox);
    Check(g_flags.size() == 5, "... once");

    ime::ResetForTest(&kApi);
    g_flags.clear();
    ime::Sync(g_hwnd, kBox);
    Check(g_flags.empty(), "a game without such a box: the input method is never touched");
    g_wanted = ime::Wanted::No;
    ime::Sync(g_hwnd, kBox);
    Check(g_flags == std::vector<DWORD>{0}, "in the game from the start: off");
}

void Places()
{
    Reset(co::SaveMode::Save, "ab");
    FakePainter p;
    g_window.Draw(p, 0);
    g_going = true;
    Send(WM_IME_STARTCOMPOSITION, 0, 0);
    const int x = 100 + co::SaveWindow::kX + 24 + 12 + 20, y = 200 + co::SaveWindow::kY + 48;
    Check(g_compAt.x == x && g_compAt.y == y && g_candAt.x == x && g_candAt.y == y + 32, "the candidates: after the text, under the box");
    Check(g_candNot.top == y && g_candNot.bottom == y + 32, "... and not over it");
    g_candAt = POINT{};
    Send(WM_IME_NOTIFY, IMN_OPENCANDIDATE, 1);
    Check(g_candAt.x == x && g_toGame == 1, "... again when they open, which Windows does");

    static_assert((co::SaveWindow::kX + 24 + 12) % 11 == 0);
    g_letterWidth = 11;
    int wrong = 0; // wherever the text ends, also where that is 0
    for (int n = 0; n < 12; ++n) {
        Reset(co::SaveMode::Save, std::string(static_cast<size_t>(n), 'a'));
        g_window.Draw(p, 0);
        wrong += g_window.TextPlace().x != co::SaveWindow::kX + 24 + 12 + g_letterWidth * n;
    }
    g_letterWidth = 10;
    Check(wrong == 0, "the place: right after the text, whatever its length");
}

void Failures()
{
    Reset(co::SaveMode::Save, "");
    Compose(L"\u9577");
    g_badPlace = true;
    Compose(L"\u9577\u5b89");
    g_badPlace = false;
    FakePainter p;
    g_window.Draw(p, 0);
    Check(p.box.empty() && p.selections == 0 && g_flags.back() == IACE_DEFAULT, "an error with composed text: the box shows none of it");

    Reset(co::SaveMode::Save, "");
    g_fault = true;
    Compose(kName);
    Choose(kName);
    g_fault = false;
    Check(g_flags.back() == IACE_DEFAULT && Box().empty(), "an error: off, the input method as Windows has it");
    g_window.Char('a');
    Check(Box() == L"a", "... the keyboard's letters go on");
    g_toGame = 0;
    Compose(L"\u4e00");
    Check(g_toGame == 2, "... the messages go on to the game");
    ime::Sync(g_hwnd, kBox);
    Check(g_flags.size() == 2, "... and it is not tried again");

    Reset(co::SaveMode::Save, "", nullptr, true);
    Compose(kName);
    Check(g_flags.empty() && Box().empty() && g_toGame == 2, "without imm32.dll's functions: nothing changes");
    ime::ResetForTest(&kApi);
    HWND other = nullptr; // a window of another thread
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr), done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    struct Shared {
        HWND *hwnd;
        HANDLE ready, done;
    } shared{&other, ready, done};
    HANDLE t = CreateThread(nullptr, 0, [](void *p) WINAPI -> DWORD {
        const Shared &s = *static_cast<const Shared *>(p);
        *s.hwnd = CreateWindowExA(0, "STATIC", "", 0, 0, 0, 1, 1, HWND_MESSAGE, nullptr, nullptr, nullptr);
        SetEvent(s.ready);
        WaitForSingleObject(s.done, 10000);
        DestroyWindow(*s.hwnd);
        return 0;
    }, &shared, 0, nullptr);
    WaitForSingleObject(ready, 10000);
    ime::Sync(other, kBox);
    Check(other && g_flags.empty(), "from another thread than the window's: nothing");
    SetEvent(done);
    WaitForSingleObject(t, 10000);
    CloseHandle(t);
    CloseHandle(ready);
    CloseHandle(done);
}

// Without an input method nothing of this is reached: the game window's other messages are none of the module's.
void OtherMessages()
{
    Reset(co::SaveMode::Save, "");
    int taken = 0;
    for (UINT m = 0; m < 0x400; ++m) {
        const bool its = (m >= WM_IME_STARTCOMPOSITION && m <= WM_IME_COMPOSITION) || (m >= WM_IME_SETCONTEXT && m <= WM_IME_REQUEST);
        LRESULT r = 0;
        taken += !its && ime::Message(g_hwnd, m, 0, 0, kBox, &r);
    }
    Check(taken == 0, "every other message goes on as before");
}

// Windows' own functions, once: on and off for a window never shown.
void Real()
{
    ime::ResetForTest(nullptr);
    const auto there = [] {
        const HMODULE dll = GetModuleHandleW(L"imm32.dll");
        using Get_fn = HIMC(WINAPI *)(HWND);
        using Release_fn = BOOL(WINAPI *)(HWND, HIMC);
        const auto get = reinterpret_cast<Get_fn>(reinterpret_cast<void *>(GetProcAddress(dll, "ImmGetContext")));
        const auto release = reinterpret_cast<Release_fn>(reinterpret_cast<void *>(GetProcAddress(dll, "ImmReleaseContext")));
        const HIMC c = get(g_hwnd);
        if (c) {
            release(g_hwnd, c);
        }
        return c != nullptr;
    };
    g_wanted = ime::Wanted::No;
    ime::Sync(g_hwnd, kBox);
    const bool off = !there();
    g_wanted = ime::Wanted::Yes;
    ime::Sync(g_hwnd, kBox);
    const bool on = there();
    Check(off && on, "Windows itself: off, and on again");
}

} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    core::diag::InstallExceptionLog(); // an error under a guard is caught, as in the DLL
    g_hwnd = CreateWindowExA(0, "STATIC", "", 0, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    Texts();
    Letters();
    Long();
    Clicks();
    OnAndOff();
    Places();
    Failures();
    OtherMessages();
    Real();
    DestroyWindow(g_hwnd);
    std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
