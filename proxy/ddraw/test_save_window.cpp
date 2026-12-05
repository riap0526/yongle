// Offline test of core/options/save_window (no DLL, no game): the Load / Save / Delete window with a fake painter and
// made-up files: what is selected at the start, the filter, the name box's rules, clicks, the double click, keys, the
// sort button, what is drawn (the file's time, a file the game cannot open, a message in place of the title).
#include "core/options/save_window.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace co = core::options;
namespace sf = core::options::save_files;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-72s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) ++g_failures;
}

struct Drawn {
    std::string text;
    int x, y;
    co::Font font;
};

class FakePainter : public co::Painter {
public:
    std::vector<Drawn> texts;
    int strips = 0, carets = 0;
    void Panel(int, int, int, int) override {}
    void Inset(int, int, int, int) override {}
    void ButtonBar(int, int, int, int) override {}
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override { ++strips; }
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int x, int y, co::Font f) override { texts.push_back({t, x, y, f}); }
    int TextWidth(const char *t, co::Font) override { return 7 * static_cast<int>(std::strlen(t)); }
    void TipBox(int, int, int, int) override {}
    void Caret(int, int, co::Font) override { ++carets; }
    const Drawn *Find(const std::string &t) const
    {
        for (const auto &o : texts) {
            if (o.text == t) {
                return &o;
            }
        }
        return nullptr;
    }
};

std::string TimeText(uint64_t written)
{
    return "at " + std::to_string(written);
}

sf::Entry File(const char *name, uint64_t written, bool openable = true)
{
    sf::Entry e;
    e.name = name;
    e.file = std::string(name) + ".sav";
    e.written = written;
    e.openable = openable;
    return e;
}

std::vector<sf::Entry> Files()
{
    std::vector<sf::Entry> v = {File("Athens", 50), File("autosave_replay", 90), File("v1.2 city", 95, false),
                                File("my_city (v2)", 70), File("Sparta", 10)};
    for (int i = 0; i < 30; ++i) {
        v.push_back(File(("old " + std::to_string(i)).c_str(), static_cast<uint64_t>(i)));
    }
    return v;
}

co::SaveWindow Make(co::SaveMode mode, const std::string &name = "")
{
    co::SaveWindow w;
    co::SaveTexts t;
    t.title[0] = "Saving";
    t.title[1] = "Loading";
    t.title[2] = "Deleting";
    t.missing = "File does not exist";
    t.action[0] = "Save";
    t.action[1] = "Load";
    t.action[2] = "Delete";
    t.cancel = "Cancel";
    t.sortNewest = "Sort: newest first";
    t.sortName = "Sort: by name";
    t.filter = "Filter";
    t.newFile = "New file";
    t.saved = "Saved %s";
    t.notOpenable = "Can't open";
    w.SetTexts(t);
    w.SetTimeText(&TimeText);
    w.SetNameRules(sf::ExtraLetters{}, 1252, 20);
    w.Open(mode, Files(), sf::Order::Newest, name);
    return w;
}

// The middle of a shown row (k-th visible) and of the buttons, in window coordinates.
int RowX() { return co::SaveWindow::kX + 24 + 40; }
int RowY(int k) { return co::SaveWindow::kY + 92 + 8 + k * co::SaveWindow::kRowH + 10; }
const int kButtonsY = co::SaveWindow::kY + co::SaveWindow::kH - 41 + 12;
const int kCancelX = co::SaveWindow::kX + co::SaveWindow::kW - 24 - 48;
const int kActionX = kCancelX - 104;
const int kSortX = co::SaveWindow::kX + 24 + 80;

void Load()
{
    co::SaveWindow w = Make(co::SaveMode::Load);
    Check(w.RowCount() == 35, "load: every file listed");
    Check(w.Row(0).name == "v1.2 city" && w.Row(1).name == "autosave_replay", "load: newest first");
    Check(w.SelectedEntry() && w.SelectedEntry()->name == "autosave_replay",
          "load: the newest the game can open is selected (not the one with a '.')");
    w.Key(0x0d, false);
    co::SaveRequest r = w.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.mode == co::SaveMode::Load && r.name == "autosave_replay",
          "load: Enter asks to read the selected file");
    Check(w.Take().kind == co::SaveRequest::None, "a request is taken once");
    w.MouseDown(RowX(), RowY(0), 1000);
    w.MouseUp(RowX(), RowY(0));
    Check(w.Selected() == 0, "load: a click selects the row");
    w.MouseDown(kActionX, kButtonsY, 1100);
    w.MouseUp(kActionX, kButtonsY);
    Check(w.Take().kind == co::SaveRequest::None, "load: the Load button does nothing on a file the game cannot open");
    w.MouseDown(RowX(), RowY(3), 2000);
    w.MouseUp(RowX(), RowY(3));
    w.MouseDown(RowX(), RowY(3), 2300);
    w.MouseUp(RowX(), RowY(3));
    r = w.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.name == "Athens", "load: a double click reads the file");
    w.MouseDown(RowX(), RowY(4), 5000);
    w.MouseDown(RowX(), RowY(4), 6000);
    Check(w.Take().kind == co::SaveRequest::None, "load: two clicks far apart are not a double click");
    // The filter.
    for (char c : std::string("SPA")) {
        w.Char(static_cast<unsigned char>(c));
    }
    Check(w.RowCount() == 1 && w.Row(0).name == "Sparta" && w.Selected() == 0,
          "load: typing filters (any case) and selects the first that holds it");
    w.Key(0x08, false);
    w.Key(0x08, false);
    w.Key(0x08, false);
    Check(w.RowCount() == 35 && w.BoxText().empty(), "load: Backspace empties the filter, everything shown again");
    w.Char('.');
    Check(w.BoxText().empty(), "the box takes no '.'");
    // Scrolling.
    w.Wheel(10);
    Check(w.FirstRow() == 0, "the wheel up stops at the top");
    w.Wheel(-1);
    Check(w.FirstRow() == 3, "the wheel scrolls three rows");
    w.Key(0x22, false);
    Check(w.FirstRow() == 35 - co::SaveWindow::VisibleRows(), "Page Down stops at the last page");
    w.Key(0x1b, false);
    Check(w.Take().kind == co::SaveRequest::Close, "Esc closes");
    w.RightClick();
    Check(w.Take().kind == co::SaveRequest::Close, "a right click closes");
    // The sort button.
    w.MouseDown(kSortX, kButtonsY, 9000);
    w.MouseUp(kSortX, kButtonsY);
    r = w.Take();
    Check(r.kind == co::SaveRequest::SortChanged && w.Order() == sf::Order::Name && w.Row(0).name == "Athens",
          "the sort button sorts by name and says so");
}

void Save()
{
    co::SaveWindow w = Make(co::SaveMode::Save, "Athens");
    Check(w.BoxText() == "Athens" && w.SelectedEntry() && w.SelectedEntry()->name == "Athens",
          "save: the starting name, and its file selected");
    w.Key(0x0d, false);
    co::SaveRequest r = w.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.mode == co::SaveMode::Save && r.name == "Athens",
          "save: Enter saves under the name (the game asks before saving over it)");
    w.Char(' ');
    w.Char('2');
    Check(w.BoxText() == "Athens 2" && w.SelectedEntry() == nullptr, "save: a new name selects no file");
    FakePainter p;
    w.Draw(p);
    Check(p.Find("New file") != nullptr, "save: \"New file\" on the right for a new name");
    Check(p.carets == 1, "save: the text cursor is drawn");
    w.Touch(1000);
    FakePainter blink1, blink2, blink3;
    w.Draw(blink1, 1200);
    w.Draw(blink2, 1600);
    w.Draw(blink3, 2100);
    Check(blink1.carets == 1 && blink2.carets == 0 && blink3.carets == 1,
          "the text cursor blinks: shown, hidden after 530 ms, shown again");
    w.MouseDown(RowX(), RowY(2), 1000); // my_city (v2)
    Check(w.BoxText() == "my_city (v2)", "save: a click on a file puts its name in the box");
    w.MouseDown(RowX(), RowY(0), 2000); // v1.2 city: not openable
    Check(w.BoxText() == "my_city (v2)", "save: a file the game cannot open does not give its name");
    for (int i = 0; i < 30; ++i) {
        w.Char('x');
    }
    Check(w.BoxText().size() == 20, "save: the name stops at the longest length");
    w.Key(0x24, false); // Home
    w.Key(0x2e, false); // Delete
    Check(w.BoxText().compare(0, 4, "y_ci") == 0, "save: Home and Delete edit at the cursor");
    co::SaveWindow empty = Make(co::SaveMode::Save, "");
    empty.Key(0x0d, false);
    Check(empty.Take().kind == co::SaveRequest::None, "save: nothing to save under an empty name");
    empty.Char(' ');
    Check(empty.BoxText().empty(), "save: a name does not start with a space");
}

void Delete()
{
    co::SaveWindow w = Make(co::SaveMode::Delete);
    Check(w.SelectedEntry() == nullptr, "delete: nothing selected at the start");
    w.Key(0x0d, false);
    Check(w.Take().kind == co::SaveRequest::None, "delete: Enter with nothing selected does nothing");
    w.MouseDown(RowX(), RowY(0), 1000);
    w.MouseDown(RowX(), RowY(0), 1100);
    Check(w.Take().kind == co::SaveRequest::None, "delete: a double click never deletes");
    w.MouseDown(kActionX, kButtonsY, 2000);
    w.MouseUp(kActionX, kButtonsY);
    co::SaveRequest r = w.Take();
    Check(r.kind == co::SaveRequest::Delete && r.name == "v1.2 city.sav",
          "delete: the Delete button asks to delete the file by its own name (also one the game cannot open)");
    std::vector<sf::Entry> rest = Files();
    rest.erase(rest.begin() + 2);
    w.SetFiles(rest);
    Check(w.RowCount() == 34 && w.SelectedEntry() == nullptr, "delete: the list again, nothing selected");
}

void Drawing()
{
    co::SaveWindow w = Make(co::SaveMode::Load);
    FakePainter p;
    w.Draw(p);
    Check(p.Find("Loading") != nullptr && p.Find("Load") != nullptr && p.Find("Cancel") != nullptr,
          "draw: the title and the buttons");
    Check(p.Find("autosave_replay.sav") != nullptr && p.Find("Saved at 90") != nullptr,
          "draw: the selected file and when it was saved, on the right");
    Check(p.strips == 1, "draw: the selected row on a strip");
    Check(p.Find("Sort: newest first") != nullptr, "draw: the sort button says the order");
    Check(p.Find("Filter") != nullptr, "draw: the empty filter's hint");
    w.MouseDown(RowX(), RowY(0), 1000);
    FakePainter q;
    w.Draw(q);
    const Drawn *row = q.Find("v1.2 city.sav");
    Check(q.Find("Can't open") != nullptr && row != nullptr, "draw: a file the game cannot open says so");
    const Drawn *load = q.Find("Load");
    Check(load != nullptr && load->font == co::Font::Disabled, "draw: the Load button disabled for it");
    w.ShowMessage("File does not exist");
    FakePainter m;
    w.Draw(m);
    Check(m.Find("File does not exist") != nullptr && m.Find("Loading") == nullptr, "draw: a message in place of the title");
    w.Key(0x28, false);
    FakePainter n;
    w.Draw(n);
    Check(n.Find("Loading") != nullptr, "draw: the title again after the next key");
}

} // namespace

int main()
{
    Load();
    Save();
    Delete();
    Drawing();
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
