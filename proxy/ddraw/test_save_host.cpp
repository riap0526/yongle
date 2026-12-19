// Offline test of core/options/save_host: the save window in a game on a fake game layer (no DLL, no game), through
// the options window's input slot: opening in each mode, the starting name, Load and Save handed to the game at the
// next loop pass, a save the player declined opening the window again, a file gone since the window opened, Cancel,
// the sort button remembered, and an error while drawing (closed, the game's own dialog from then on). Makes and
// removes test_save_host_tmp\; the Recycle Bin is not used.
#include "core/diag/guard.h"
#include "core/display/virtual_display.h"
#include "core/options/options_host.h"
#include "core/options/pause_menu.h"
#include "core/options/save_host.h"
#include "core/settings/settings.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace co = core::options;
namespace oh = core::options::options_host;
namespace pm = core::options::pause_menu;
namespace sh = core::options::save_host;

// ---------------------------------------------------------------------------------------------------------------
// What the hosts use from the rest of the core, faked

const core::display::ModalInput *g_modal = nullptr;
std::string g_sortValue = "newest", g_requested;
bool g_capture = false;

namespace core::display {
void SetModalInput(const ModalInput *input) { g_modal = input; }
} // namespace core::display
namespace core::input::keys {
bool IsOptionsKey(unsigned, unsigned) { return false; }
} // namespace core::input::keys
namespace core::settings {
void RequestSave() {}
void RunPending() {}
int Find(const char *, const char *) { return -1; }
int Register(const Item &) { return 7; }
void Value(int, char *out, size_t size) { std::snprintf(out, size, "%s", g_sortValue.c_str()); }
void Request(int, const char *value, bool) { g_requested = value; }
} // namespace core::settings
namespace core::ui {
void SetOtherCapture(bool waiting, unsigned) { g_capture = waiting; }
bool g_typing = false;
void SetTypingCapture(bool typing) { g_typing = typing; }
void SetListedElsewhere(const int *, int) {}
} // namespace core::ui
namespace core::options::setting_rows {
std::vector<int> g_none;
void Clear() {}
void SetDry(bool) {}
bool Dry() { return false; }
const std::vector<int> &Listed() { return g_none; }
} // namespace core::options::setting_rows

namespace {

int g_failures = 0;
void Check(bool ok, const char *what)
{
    std::printf("%-78s %s\n", what, ok ? "ok" : "FAILED");
    g_failures += ok ? 0 : 1;
}

bool g_fault = false;
class FakePainter : public co::Painter {
public:
    std::vector<std::string> texts;
    void Fault()
    {
        if (g_fault) {
            *static_cast<volatile int *>(nullptr) = 1; // an access violation, as a fault in the game's art would be
        }
    }
    void Panel(int, int, int, int) override { Fault(); }
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override {}
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int, int, co::Font) override { texts.push_back(t); }
    int TextWidth(const char *t, co::Font) override { return 7 * static_cast<int>(std::strlen(t)); }
    void TipBox(int, int, int, int) override {}
    bool Has(const char *t) const
    {
        for (const auto &s : texts) {
            if (s == t) return true;
        }
        return false;
    }
};
FakePainter g_painter;
int g_redraws = 0;

void Origin(int *x, int *y) { *x = *y = 0; }
void BeginDraw() { g_painter.texts.clear(); }
void Redraw() { ++g_redraws; }
void Click() {}
bool CanDraw(unsigned long) { return true; }
void Act(int) {}
std::vector<co::Page> Pages() { return {}; }
bool Reserved(unsigned, unsigned) { return false; }
// The game's picture: none, or (g_frameOn) a 16-bit one of our own.
bool g_frameOn = false;
std::vector<unsigned char> g_frame(800 * 600 * 2);
bool Frame(oh::GameFrame *f)
{
    if (!g_frameOn) {
        return false;
    }
    *f = oh::GameFrame{g_frame.data(), 800 * 2, 800, 600, 0};
    return true;
}

// The preview: every file is a 2 x 2 map of a city of 1,234 people.
bool PreviewRead(const unsigned char *, size_t, co::save_preview::Preview *out, std::string *)
{
    out->mapWidth = out->mapHeight = 2;
    out->tiles.assign(4, co::save_preview::Tile{});
    out->population = 1234;
    return true;
}
void PreviewWords(const co::save_preview::Preview &, std::string *city, std::string *date, std::string *)
{
    *city = "Preview City";
    *date = "Nov 584 BC";
}

const pm::PauseGame kPause("test", g_painter, co::MenuLook(), &Origin, &BeginDraw, &Redraw, &Click, &CanDraw, &Act,
                           &oh::PauseOptionsKey);
const oh::OptionsGame kOptions(kPause, "Options", &Pages, oh::kNoHotkeys, &Reserved, nullptr, 0, false, &Frame);

const char *const kDir = "test_save_host_tmp\\";
std::string g_city = "New Atlantis.", g_last = "older";
int g_confirms = 0;
co::SaveMode g_confirmMode = co::SaveMode::Delete;
std::string g_confirmName;
bool g_confirmDone = true;

// The games' own function gives the folder without its last backslash.
std::string Folder() { return std::string(kDir, std::strlen(kDir) - 1); }
std::string City() { return g_city; }
std::string Last() { return g_last; }
void Texts(co::SaveTexts *t)
{
    t->title[0] = "Saving adventure";
    t->title[1] = "Loading adventure";
    t->title[2] = "Delete a file";
    t->missing = "File does not exist";
}
bool g_previewAtConfirm = false; // the preview's words in the picture when the game's dialog code ran
bool Confirm(co::SaveMode mode, const char *name)
{
    g_previewAtConfirm = g_painter.Has("Preview City") && g_painter.Has("Population:");
    ++g_confirms;
    g_confirmMode = mode;
    g_confirmName = name;
    return g_confirmDone;
}

const sh::SaveGame kSave(kPause, &Folder, &City, &Last, &Texts, &Confirm, core::options::save_files::ExtraLetters{},
                         co::Font::Disabled,
                         &Frame, nullptr, nullptr, nullptr);

void Touch(const char *name, int minutesAgo)
{
    const std::string path = std::string(kDir) + name;
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER t{{now.dwLowDateTime, now.dwHighDateTime}};
    t.QuadPart -= static_cast<ULONGLONG>(minutesAgo) * 600000000ull;
    FILETIME ft{t.LowPart, t.HighPart};
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
}

void Send(UINT m, WPARAM w, int x = 0, int y = 0)
{
    g_modal->message(m, w, 0, x, y);
}

void Draw()
{
    oh::OnPresent(0);
}

} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // every line out before a crash
    CreateDirectoryA("test_save_host_tmp", nullptr);
    Touch("Athens.sav", 30);
    Touch("Sparta.sav", 5);
    Touch("Troy.sav", 60);
    core::diag::InstallExceptionLog(); // an error under a guard is caught, as in the DLL
    sh::RegisterSettings();
    oh::Attach(kOptions);
    sh::Attach(kSave);

    // The preview's date as the games' top panels write it.
    Check(sh::DateText("Nov", -584, "BC", "AD") == "Nov 584 BC" && sh::DateText("Jan", 0, "BC", "AD") == "Jan AD 0" &&
              sh::DateText("Mar", 12, "BCE", "CE") == "Mar CE 12",
          "a date: the number and the word before the common era, the word and the number after");

    // Load: the newest file selected; Enter closes the window and hands it to the game at the next loop pass.
    Check(sh::Open(co::SaveMode::Load) && sh::IsOpen() && oh::IsOpen() && g_modal->active(),
          "load: opens; the game is paused and the input slot is the window's");
    Check(g_capture && core::ui::g_typing,
          "load: the window takes every key but the function keys (our screenshot and report keys still work)");
    Draw();
    Check(g_painter.Has("Loading adventure") && g_painter.Has("Sparta.sav"), "load: the game's title, the newest file");
    Send(WM_KEYDOWN, VK_RETURN);
    Check(!sh::IsOpen() && !g_capture && g_confirms == 0, "load: Enter closes the window; nothing handed over yet");
    sh::RunPending();
    Check(g_confirms == 1 && g_confirmMode == co::SaveMode::Load && g_confirmName == "Sparta",
          "load: handed to the game at the next loop pass");
    sh::RunPending();
    Check(g_confirms == 1, "load: only once");

    // A file gone since the window opened: the game's own "File does not exist", the window stays.
    sh::Open(co::SaveMode::Load);
    DeleteFileA((std::string(kDir) + "Sparta.sav").c_str());
    Send(WM_KEYDOWN, VK_RETURN);
    Draw();
    Check(sh::IsOpen() && g_painter.Has("File does not exist") && !g_painter.Has("Sparta.sav"),
          "load: a file gone meanwhile says so; the list again");
    Send(WM_KEYDOWN, VK_ESCAPE);
    sh::RunPending();
    Check(!sh::IsOpen() && g_confirms == 1, "Esc closes; nothing handed over");

    // Save: the city's name cleaned as the starting name; declined (No to "overwrite?"): the window again.
    Check(sh::Open(co::SaveMode::Save), "save: opens");
    Draw();
    Check(g_painter.Has("New file"), "save: the city's name (its '.' dropped) is a new file");
    g_confirmDone = false;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirms == 2 && g_confirmMode == co::SaveMode::Save && g_confirmName == "New Atlantis",
          "save: the name handed to the game");
    Check(sh::IsOpen(), "save: declined by the player: the window again");
    g_confirmDone = true;
    Send(WM_CHAR, '2');
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(!sh::IsOpen() && g_confirmName == "New Atlantis2", "save: the name as it was, typed on, then saved");
    g_city = "";
    sh::Open(co::SaveMode::Save);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_confirmName == "older", "save: no city: the last name read or saved");

    // From the pause menu: Cancel and a save done bring it back; a load goes to the city.
    pm::Open("Pause", {"Load", "Save"});
    pm::Close("an item");
    sh::FromPauseMenu();
    sh::Open(co::SaveMode::Load);
    Send(WM_KEYDOWN, VK_ESCAPE);
    Check(!sh::IsOpen() && pm::IsOpen(), "from the pause menu: Cancel brings the pause menu back");
    pm::Close("an item");
    sh::FromPauseMenu();
    sh::Open(co::SaveMode::Save);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(!sh::IsOpen() && pm::IsOpen(), "from the pause menu: a save done brings it back");
    pm::Close("an item");
    sh::FromPauseMenu();
    sh::Open(co::SaveMode::Load);
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(!sh::IsOpen() && !pm::IsOpen(), "from the pause menu: a load goes to the city");
    sh::Open(co::SaveMode::Load);
    Send(WM_KEYDOWN, VK_ESCAPE);
    Check(!pm::IsOpen(), "from the File menu: Cancel does not open the pause menu");

    // A longer list scrolled, a save declined: the window again with the list where it was (not scrolled anew).
    char name[16];
    for (int i = 0; i < 25; ++i) {
        std::snprintf(name, sizeof(name), "z%02d.sav", i);
        Touch(name, 100 + i); // after Athens and Troy, newest first
    }
    g_city = "z05";
    sh::Open(co::SaveMode::Save);
    Send(WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA)); // three rows down: z05 (row 7) still shown
    Draw();
    Check(!g_painter.Has("Athens.sav") && g_painter.Has("z20.sav"), "a long list: scrolled three rows");
    g_confirmDone = false;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    g_confirmDone = true;
    Draw();
    Check(sh::IsOpen() && g_confirmName == "z05" && !g_painter.Has("Athens.sav") && g_painter.Has("z20.sav"),
          "save declined: the list where it was");
    Send(WM_KEYDOWN, VK_ESCAPE);
    g_city = "New Atlantis.";

    // The sort button: remembered in the setting.
    sh::Open(co::SaveMode::Delete);
    const int sortX = co::SaveWindow::kX + 24 + 80, sortY = co::SaveWindow::kY + co::SaveWindow::kH - 41 + 12;
    Send(WM_LBUTTONDOWN, 0, sortX, sortY);
    Send(WM_LBUTTONUP, 0, sortX, sortY);
    Check(g_requested == "name", "the sort button's order is remembered (the setting)");
    Draw();
    Check(g_painter.Has("Delete a file"), "delete: the game's title");
    Send(WM_KEYDOWN, VK_ESCAPE);

    // The preview: drawn with the window, and also into the game's picture before a save goes to the game (its own
    // "overwrite?" box shows over that picture).
    co::save_preview_loader::SetSynchronousForTest(true);
    sh::AttachPreview(sh::PreviewGame(&PreviewRead,
                                      co::save_minimap::Sg3Setup(L"test_save_host_tmp\\none.sg3", 0, 0x3a, 1, {}, {}, {}),
                                      &PreviewWords, L"test_save_host_tmp\\none.sg3", 1, 2));
    g_frameOn = true;
    g_city = "Athens"; // a file that is there: Save starts on it
    Check(sh::Open(co::SaveMode::Save), "preview: the save window opens");
    Draw();
    Sleep(200); // the file is read 150 ms after it is selected
    Draw();
    Check(g_painter.Has("Preview City") && g_painter.Has("Population:") && g_painter.Has("1,234"),
          "preview: the selected file's words with the window");
    g_confirmDone = false;
    Send(WM_KEYDOWN, VK_RETURN);
    sh::RunPending();
    Check(g_previewAtConfirm, "preview: also in the picture under the game's own \"overwrite?\" box");
    g_confirmDone = true;
    Send(WM_KEYDOWN, VK_ESCAPE);
    g_frameOn = false;
    g_city = "New Atlantis.";
    sh::Open(co::SaveMode::Delete); // open again for the error below

    // An error while drawing: closed, and the game's own dialog from then on.
    g_fault = true;
    Draw();
    g_fault = false;
    Check(!sh::IsOpen() && !g_capture, "an error while drawing closes the window");
    Check(!sh::Open(co::SaveMode::Load) && !sh::Available(), "... and it is not available any more");

    for (const char *f : {"Athens.sav", "Troy.sav"}) {
        DeleteFileA((std::string(kDir) + f).c_str());
    }
    for (int i = 0; i < 25; ++i) {
        std::snprintf(name, sizeof(name), "z%02d.sav", i);
        DeleteFileA((std::string(kDir) + name).c_str());
    }
    RemoveDirectoryA("test_save_host_tmp");
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
