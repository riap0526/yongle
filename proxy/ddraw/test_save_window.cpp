// Offline test of core/options/save_window (no DLL, no game): the Load / Save / Delete window with a fake painter and
// made-up files: what is selected at the start, the filter, the name box's rules, clicks, the double click, keys, the
// sort button, what is drawn (the file's time, a file the game cannot open, a message in place of the title).
#include "core/lang/convert.h"
#include "core/options/save_window.h"
#include "core/save/file_names.h"
#include "draw_longer.h"
#include "draw_record.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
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
    std::vector<longer::Bar> bars;
    void ButtonBar(int x, int y, int w, int) override { bars.push_back({x, y, w, 25}); }
    void Frame(int, int, int, int) override {}
    void Strip(int, int, int) override { ++strips; }
    void Check(int, int, bool) override {}
    void ArrowButton(int, int, co::Arrow, co::ArrowState) override {}
    void Knob(int, int) override {}
    void Thumb(int, int) override {}
    void Line(int, int, int) override {}
    void Text(const char *t, int x, int y, co::Font f) override
    {
        RecordDraw("text", t, x, y, 0, static_cast<int>(f));
        texts.push_back({t, x, y, f});
    }
    int TextWidth(const char *t, co::Font f) override
    {
        RecordDraw("width", t, 0, 0, 0, static_cast<int>(f));
        return 7 * static_cast<int>(std::strlen(t));
    }
    struct Tip {
        int x, y, w, h;
    };
    std::vector<Tip> tips;
    void TipBox(int x, int y, int w, int h) override { tips.push_back({x, y, w, h}); }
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
    sf::Entry e = sf::Named(core::save::file_names::FromAnsi(std::string(name) + ".sav", CP_UTF8), 1000);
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
    t.saved = "Saved {0}";
    t.notOpenable = "Can't open";
    w.SetTexts(t);
    w.SetTimeText(&TimeText);
    w.SetNameRules(sf::ExtraLetters{}, 1252, 20, 0);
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

// A text or a file's name too long for its line is cut between two letters, and a name is drawn as one of its whole.
void CutTexts()
{
    std::string accents;
    for (int k = 0; k < 80; ++k) {
        accents += "\xc3\xa9";
    }
    size_t noteCut[2] = {}, nameCut[2] = {}; // bytes left, with one more letter in front the second time
    bool same = true;
    for (int more = 0; more < 2; ++more) {
        const std::string text = std::string(static_cast<size_t>(more), 'a') + accents;
        std::vector<sf::Entry> files = {File(("n" + text).c_str(), 90)};
        files[0].note = "t" + text;
        co::SaveWindow w = Make(co::SaveMode::Load);
        w.Open(co::SaveMode::Load, files, sf::Order::Newest, "");
        FakePainter p;
        w.Draw(p, 0);
        for (const auto &o : p.texts) {
            if (o.text.size() < 10 || o.text.compare(o.text.size() - 3, 3, "...") != 0) {
                continue;
            }
            const std::string cut = o.text.substr(0, o.text.size() - 3);
            const bool note = cut[0] == 't';
            const std::string whole = (note ? "t" : "n") + text;
            same = same && whole.compare(0, cut.size(), cut) == 0;
            (note ? noteCut : nameCut)[more] = cut.size();
        }
    }
    Check(same && noteCut[0] % 2 == 1 && noteCut[1] % 2 == 0 && noteCut[1] > 0, "a long text is cut between two letters");
    Check(nameCut[0] % 2 == 1 && nameCut[1] % 2 == 0 && nameCut[1] > 0, "... a file's name too");
}

void Load()
{
    co::SaveWindow w = Make(co::SaveMode::Load);
    Check(w.RowCount() == 35, "load: every file listed");
    Check(w.Row(0).shownName == "v1.2 city" && w.Row(1).shownName == "autosave_replay", "load: newest first");
    Check(w.SelectedEntry() && w.SelectedEntry()->shownName == "autosave_replay",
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
    Check(w.RowCount() == 1 && w.Row(0).shownName == "Sparta" && w.Selected() == 0,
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
    Check(r.kind == co::SaveRequest::SortChanged && w.Order() == sf::Order::Name && w.Row(0).shownName == "Athens",
          "the sort button sorts by name and says so");
}

void Save()
{
    co::SaveWindow w = Make(co::SaveMode::Save, "Athens");
    Check(w.BoxText() == "Athens" && w.SelectedEntry() && w.SelectedEntry()->shownName == "Athens",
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
    // Two files of the name, the .svx one that this run cannot read: saving would put the new one in its place.
    for (const bool newer : {true, false}) { // which of the two is listed first
        w = Make(co::SaveMode::Save, "");
        std::vector<sf::Entry> two = Files();
        sf::Entry ours = sf::Named(L"Troy.svx", 1000);
        ours.written = newer ? 201 : 199;
        ours.openable = false;
        ours.note = "From a newer version.";
        two.push_back(ours);
        two.push_back(File("Troy", 200));
        w.Open(co::SaveMode::Save, two, sf::Order::Newest, "Troy");
        auto refused = [&](const char *how) {
            FakePainter seen;
            w.Draw(seen);
            const Drawn *button = seen.Find("Save");
            w.Key(0x0d, false);
            const bool enter = w.Take().kind == co::SaveRequest::None;
            w.MouseDown(kActionX, kButtonsY, 9000);
            w.MouseUp(kActionX, kButtonsY);
            Check(enter && w.Take().kind == co::SaveRequest::None && w.BoxText() == "Troy" && button &&
                      button->font == co::Font::Disabled && seen.Find("From a newer version.") && seen.Find("Saved at " +
                      std::to_string(ours.written)), how);
        };
        refused("save: another file of the name cannot be read: not saved over, the reason shown (the name it opens with)");
        w.MouseDown(RowX(), RowY(newer ? 1 : 0), 20000); // the .sav, which can be read
        refused("... after a click on the one that can be read");
        w.MouseDown(RowX(), RowY(newer ? 1 : 0), 20100); // twice: as Save
        refused("... after a double click on it");
        w.Key(0x28, false); // Down, to the first after both, and up again
        w.Key(0x28, false);
        w.Key(0x26, false);
        Check(w.Selected() >= 0, "... the arrow keys go past the two");
    }
    w = Make(co::SaveMode::Load);
    {
        std::vector<sf::Entry> two = {File("Troy", 200)};
        sf::Entry ours = sf::Named(L"Troy.svx", 1000);
        ours.written = 100;
        ours.openable = false;
        ours.note = "From a newer version.";
        two.push_back(ours);
        w.Open(co::SaveMode::Load, two, sf::Order::Newest, "");
        w.MouseDown(RowX(), RowY(0), 30000);
        FakePainter good;
        w.Draw(good);
        Check(w.SelectedEntry() && w.SelectedEntry()->openable && good.Find("Saved at 200") &&
                  !good.Find("From a newer version."),
              "load: one that can be read beside another of its name that cannot: its own on the right");
        w.Open(co::SaveMode::Load, two, sf::Order::Newest, "");
        w.Key(0x0d, false);
        Check(w.Take().kind == co::SaveRequest::Confirm, "load: the one that can be read is, whatever else has its name");
    }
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
    Check(r.kind == co::SaveRequest::Delete && r.real == L"v1.2 city.sav",
          "delete: the Delete button asks to delete the file by its own name (also one the game cannot open)");
    std::vector<sf::Entry> rest = Files();
    rest.erase(rest.begin() + 2);
    w.SetFiles(rest);
    Check(w.RowCount() == 34 && w.SelectedEntry() == nullptr, "delete: the list again, nothing selected");
}

// Two files of one name (a save and its export in the other extension, the same time): the selection is found again
// by the file, never moved to the other one.
void SameName()
{
    auto twin = [](const wchar_t *ext) {
        sf::Entry e = sf::Named(std::wstring(L"Athens") + ext, 50);
        e.written = 50;
        return e;
    };
    const std::vector<sf::Entry> both = {twin(L".sav"), twin(L".svx"), File("Sparta", 10)};
    co::SaveWindow w = Make(co::SaveMode::Load);
    w.SetFiles(both);
    w.SelectFile(L"Athens.svx");
    Check(w.SelectedEntry() && w.SelectedEntry()->real == L"Athens.svx", "same name: the .svx selected by its file");
    w.SetFiles(both);
    Check(w.SelectedEntry() && w.SelectedEntry()->real == L"Athens.svx", "same name: still the .svx after a new list");
    w.Char('a');
    Check(w.SelectedEntry() && w.SelectedEntry()->real == L"Athens.svx", "same name: still the .svx after the filter");
    w.Key(0x08, false);
    w.MouseDown(kSortX, kButtonsY, 9000);
    w.MouseUp(kSortX, kButtonsY);
    Check(w.SelectedEntry() && w.SelectedEntry()->real == L"Athens.svx", "same name: still the .svx after a sort change");
    // Delete: once the selected file is gone, nothing is selected (not the other file of its name).
    co::SaveWindow d = Make(co::SaveMode::Delete);
    d.SetFiles(both);
    d.SelectFile(L"Athens.svx");
    d.MouseDown(kActionX, kButtonsY, 2000);
    d.MouseUp(kActionX, kButtonsY);
    const co::SaveRequest r = d.Take();
    d.SetFiles({twin(L".sav"), File("Sparta", 10)});
    Check(r.kind == co::SaveRequest::Delete && r.real == L"Athens.svx" && d.SelectedEntry() == nullptr,
          "same name: after the .svx is deleted nothing is selected, not the .sav of its name");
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

// What an export did: below the preview, clear of its last line and of the buttons; the title stays.
void ExportMessage()
{
    const int funds = Make(co::SaveMode::Load).Places().table + 24, bottom = co::SaveWindow::kY + co::SaveWindow::kH - 41;
    co::SaveWindow w = Make(co::SaveMode::Load);
    w.ShowExportMessage("Exported.", false);
    FakePainter one;
    w.Draw(one);
    const Drawn *m = one.Find("Exported.");
    Check(m && m->font == co::Font::Normal && one.Find("Loading") && one.Find("Loading")->font == co::Font::Title,
          "export message: an export that worked in the normal font, the title as it was");
    Check(m && m->y >= funds + 24 && m->y + 20 <= bottom && m->x > one.Find("Filter")->x + 400,
          "export message: on the right, between the funds and the buttons");
    w.ShowExportMessage("Not exported.", true);
    FakePainter bad;
    w.Draw(bad);
    Check(bad.Find("Not exported.") && bad.Find("Not exported.")->font == co::Font::Disabled && bad.Find("Loading"),
          "export message: one that failed in the font of a button that does nothing");
    auto linesOf = [&](const char *text) {
        w.ShowExportMessage(text, false);
        FakePainter p;
        w.Draw(p);
        std::vector<Drawn> found; // on the right, below the map's room
        for (const auto &o : p.texts) {
            if (o.y > funds - 100 && o.y < bottom && o.x > one.Find("Filter")->x + 400) {
                found.push_back(o);
            }
        }
        return found;
    };
    const std::vector<Drawn> lines =
        linesOf("A message of so many words that it needs more than one line on the right side.");
    Check(lines.size() == 2 && lines[0].y >= funds + 24 && lines[1].y == m->y && lines[1].y == lines[0].y + 24,
          "export message: a long one in two lines, the last where a short one is");
    const std::vector<Drawn> most =
        linesOf("A message of so very many words that it would need a good many more than two lines on the right side of "
                "the window, where the population and the funds are just above it and the buttons just below.");
    Check(most.size() == 2 && most[0].y >= funds + 24 && most[1].y == m->y,
          "export message: one that would need more than two lines ends after the second");
    w.ShowExportMessage("Exported. The old .sav file is in the Recycle Bin.", false); // the last word alone is too long
    FakePainter even;
    w.Draw(even);
    Check(even.Find("Exported. The old .sav file") && even.Find("is in the Recycle Bin."),
          "export message: two lines of about the same length");
    auto shown = [&] {
        FakePainter p;
        w.Draw(p);
        return p.Find("Exported.") != nullptr;
    };
    w.ShowExportMessage("Exported.", false);
    w.MouseMove(RowX(), RowY(3));
    Check(shown(), "export message: the mouse moving leaves it");
    w.MouseDown(RowX(), RowY(3), 1000);
    Check(!shown(), "export message: gone at the next click");
    w.ShowExportMessage("Exported.", false);
    w.Key(0x28, false);
    Check(!shown(), "export message: gone at the next key");
    w.ShowExportMessage("Exported.", false);
    w.Char('A');
    Check(!shown(), "export message: gone at the next letter");
    w.ShowExportMessage("Exported.", false);
    w.Open(co::SaveMode::Load, Files(), sf::Order::Newest, "");
    Check(!shown(), "export message: gone when the window opens again");
}

// Why the export button does nothing: only while the cursor is on it, as a tooltip within the window.
void ExportTip()
{
    const std::string why = "Can't export: a reason that is long enough to take more than one line of the tooltip.";
    constexpr int kButtonX = kActionX - 60; // the export button ends just before the action button
    auto starts = [](const FakePainter &p, const char *with) {
        for (const auto &o : p.texts) {
            if (o.text.compare(0, std::strlen(with), with) == 0) {
                return true;
            }
        }
        return false;
    };
    co::SaveWindow w = Make(co::SaveMode::Load);
    auto draw = [&](unsigned now) {
        FakePainter p;
        w.Draw(p, now);
        w.DrawTooltip(p, now);
        return p;
    };
    w.SetExport(co::SaveExport{true, false, why});
    Check(!starts(draw(1000), "Can't export"), "export tip: the cursor elsewhere: no reason anywhere in the window");
    w.MouseMove(kButtonX, kButtonsY);
    Check(draw(2000).tips.empty(), "export tip: not at once");
    const FakePainter p = draw(2100);
    Check(p.tips.size() == 1 && starts(p, "Can't export"), "export tip: the cursor on the button: the reason");
    const bool in = p.tips.size() == 1 && p.tips[0].x >= co::SaveWindow::kX && p.tips[0].y >= co::SaveWindow::kY &&
                    p.tips[0].x + p.tips[0].w <= co::SaveWindow::kX + co::SaveWindow::kW && p.tips[0].y + p.tips[0].h <= kButtonsY;
    Check(in, "export tip: within the window, above the cursor");
    w.MouseMove(kButtonX, kButtonsY - 200);
    Check(draw(3000).tips.empty(), "export tip: gone when the cursor leaves the button");
    w.MouseMove(kButtonX, kButtonsY);
    draw(4000);
    w.SetExport(co::SaveExport{true, true, ""});
    Check(draw(4200).tips.empty(), "export tip: none on a button that can be used");
}

// The clipboard: a fake holding UTF-16 text.
std::wstring g_clip;
std::wstring ClipGet() { return g_clip; }
void ClipSet(const std::wstring &t) { g_clip = t; }

class SelectionPainter : public FakePainter {
public:
    int selections = 0, selX = 0, selW = 0;
    struct Px {
        int x, y, w, h;
    };
    std::vector<Px> pixels;
    void Selection(int x, int, int w, int) override
    {
        ++selections;
        selX = x;
        selW = w;
    }
    void Pixels(int x, int y, int w, int h, const uint16_t *, int) override { pixels.push_back({x, y, w, h}); }
};

class NamePainter : public FakePainter {
public:
    std::vector<std::pair<std::string, std::string>> names;
    void NameText(const std::string &name, const std::string &whole, int, int, co::Font) override
    {
        names.emplace_back(name, whole);
    }
    int NameTextWidth(const std::string &name, const std::string &whole, co::Font f) override
    {
        names.emplace_back(name, whole);
        return TextWidth(name.c_str(), f);
    }
};

// A name of letters the game has not: in the box as characters, edited one at a time, given back whole.
void OtherLetters()
{
    const std::wstring own = L"\u5929\u58c7\U0001f3db";
    const std::string shown = "\xe5\xa4\xa9\xe5\xa3\x87\xf0\x9f\x8f\x9b";
    sf::Entry e;
    e.real = own + L".svx";
    e.shownName = shown;
    e.shownFile = shown + ".svx";
    e.gameName = "file-0123abcd";
    e.gameFile = "file-0123abcd.svx";
    e.openable = true;
    sf::Entry longer = e;
    longer.shownName.clear();
    for (int i = 0; i < 60; ++i) {
        longer.shownName += "\xe5\xa4\xa9";
    }
    longer.shownFile = longer.shownName + ".svx";
    longer.real = L"longer.svx";
    co::SaveWindow w;
    w.SetNameRules(sf::ExtraLetters{}, 950, 20, 100);
    w.SetClipboard(co::Clipboard{&ClipGet, &ClipSet});
    w.Open(co::SaveMode::Save, {e}, sf::Order::Newest, shown);
    Check(w.BoxText() == shown && w.Caret() == 3 && w.Selected() == 0, "other letters: the name whole, a character each");
    w.Key(VK_RETURN, false);
    co::SaveRequest r = w.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.name == "file-0123abcd" && r.shown == shown,
          "other letters: Save over it: the row's name for the game");
    w.Key('A', true);
    w.Key('C', true);
    Check(g_clip == own, "other letters: copied as they are");
    w.Key(VK_END, false);
    w.Key(VK_LEFT, false);
    w.Key(VK_BACK, false);
    Check(w.BoxText() == "\xe5\xa4\xa9\xf0\x9f\x8f\x9b" && w.Caret() == 1 && w.Selected() == -1,
          "other letters: Left and Backspace take one character");
    w.Key(VK_DELETE, false);
    w.Char('2');
    Check(w.BoxText() == "\xe5\xa4\xa9" "2", "other letters: Delete takes one, a letter typed after it");
    w.Key(VK_RETURN, false);
    r = w.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.name.empty() && r.shown == "\xe5\xa4\xa9" "2",
          "other letters: a new name: the owner's to find the game's for");
    FakePainter p;
    w.Draw(p, 0);
    Check(p.Find("\xe5\xa4\xa9" "2") != nullptr, "other letters: drawn as they are");
    NamePainter names;
    w.Open(co::SaveMode::Load, {e, longer}, sf::Order::Name, "");
    w.Draw(names, 0);
    w.Open(co::SaveMode::Save, {e, longer}, sf::Order::Name, longer.shownName);
    w.Draw(names, 0);
    int cut = 0, inBox = 0;
    bool ofWhole = true;
    for (const auto &[part, whole] : names.names) {
        ofWhole = ofWhole && (whole == e.shownFile || whole == longer.shownFile || whole == longer.shownName);
        cut += part.ends_with("...") && whole == longer.shownFile;
        inBox += !part.empty() && part != whole && whole == longer.shownName;
    }
    Check(ofWhole && cut > 0 && inBox > 0, "other letters: a part of a name is drawn with the whole name given");
    w.SetNameRules(sf::ExtraLetters{}, 1252, 20, 0);
    w.Open(co::SaveMode::Save, {}, sf::Order::Newest, shown);
    w.Key(VK_RETURN, false);
    Check((w.Take().kind == co::SaveRequest::None) == (GetACP() != 65001),
          "other letters: where the game can have no name for it: no Save");
    g_clip.clear();
}

void Clipboard()
{
    constexpr int kCtrlA = 'A', kCtrlC = 'C', kCtrlV = 'V', kCtrlX = 'X', kInsert = 0x2d, kDel = 0x2e, kLeft = 0x25,
                  kRight = 0x27, kBack = 0x08;
    co::SaveWindow w = Make(co::SaveMode::Save, "Athens");
    static const unsigned char kLetters[] = {0xe9, 0}; // the western code page's e acute: typable
    w.SetNameRules(sf::ExtraLetters{kLetters, 1252}, 1252, 20, 0);
    w.SetClipboard(co::Clipboard{&ClipGet, &ClipSet});
    g_clip.clear();
    w.Key(kCtrlC, true);
    Check(g_clip.empty(), "clipboard: Ctrl+C without a selection copies nothing");
    w.Key(kCtrlA, true);
    Check(w.HasSelection() && w.Caret() == 6, "clipboard: Ctrl+A selects the whole name");
    w.Char(0x01);
    w.Char(0x03);
    w.Char(0x16);
    w.Char(0x18);
    Check(w.BoxText() == "Athens" && w.HasSelection(), "clipboard: the control characters of Ctrl+A/C/V/X type nothing");
    SelectionPainter p;
    w.Draw(p);
    Check(p.selections == 1 && p.selW == 7 * 6 + 2, "clipboard: the selection highlighted under the name");
    w.Key(kCtrlC, true);
    Check(g_clip == L"Athens", "clipboard: Ctrl+C copies the selection");
    w.Char('Z');
    Check(w.BoxText() == "Z" && !w.HasSelection(), "clipboard: a letter typed replaces the selection");
    w.Key(kCtrlV, true);
    Check(w.BoxText() == "ZAthens" && w.Caret() == 7, "clipboard: Ctrl+V pastes at the caret");
    w.Key(kCtrlA, true);
    w.Key(kCtrlX, true);
    Check(w.BoxText().empty() && g_clip == L"ZAthens", "clipboard: Ctrl+X cuts");
    g_clip = L" a\tb\nc \x4e2d\x00e9!?d";
    w.Key(kInsert, false, true);
    Check(w.BoxText() == "abc \xc3\xa9!d", "clipboard: Shift+Insert pastes as typed: no leading space, tab, new line, "
                                        "letter the code page lacks or untypable '?'");
    w.Key(kCtrlA, true);
    w.Key(kInsert, true);
    Check(g_clip == L"abc \x00e9!d", "clipboard: Ctrl+Insert copies (the code page's letter back as it was)");
    w.Key(kDel, false, true);
    Check(w.BoxText().empty() && g_clip == L"abc \x00e9!d", "clipboard: Shift+Delete cuts");
    g_clip = std::wstring(40, L'x');
    w.Key(kCtrlV, true);
    Check(w.BoxText().size() == 20, "clipboard: a paste stops at the longest name");
    w.Key(kCtrlA, true);
    w.Key(kLeft, false);
    Check(!w.HasSelection() && w.Caret() == 0, "clipboard: Left leaves the selection at its start");
    w.Key(kCtrlA, true);
    w.Key(kRight, false);
    Check(!w.HasSelection() && w.Caret() == 20, "clipboard: Right at its end");
    w.Key(kCtrlA, true);
    w.Key(kBack, false);
    Check(w.BoxText().empty(), "clipboard: Backspace deletes the selection");
    g_clip.clear();
    w.Key(kCtrlV, true);
    Check(w.BoxText().empty(), "clipboard: an empty clipboard pastes nothing");
    Check(sf::Narrow(L"a\x4e2d" L"b", 950) == "ab" && sf::Narrow(L"\x00e9", 1252) == "\xe9",
          "clipboard: a double-byte letter of code page 950 is left out whole, not split in two bytes");
    co::SaveWindow filter = Make(co::SaveMode::Load);
    filter.SetClipboard(co::Clipboard{&ClipGet, &ClipSet});
    g_clip = L"spar";
    filter.Key(kCtrlV, true);
    Check(filter.BoxText() == "spar" && filter.RowCount() == 1, "clipboard: a paste into the filter filters");
    filter.Key(kCtrlA, true);
    filter.Key(kCtrlX, true);
    Check(filter.RowCount() == 35, "clipboard: a cut from the filter filters again");
}

void Preview()
{
    co::SaveWindow w = Make(co::SaveMode::Load);
    co::SaveTexts t;
    t.saved = "Saved {0}";
    t.reading = "Reading...";
    t.noPreview = "No preview for this file.";
    t.population = "Population:";
    t.funds = "Funds:";
    w.SetTexts(t);
    const uint16_t icon[4] = {1, 2, 3, 4}, map[12] = {};
    w.SetIcons(co::PixelsRef{icon, 2, 2}, co::PixelsRef{icon, 2, 1});
    SelectionPainter none;
    w.DrawPreview(none);
    Check(none.texts.empty() && none.pixels.empty(), "preview: nothing before it is asked for");
    co::SavePreview v;
    v.state = co::SavePreview::State::Reading;
    w.SetPreview(v);
    SelectionPainter reading;
    w.DrawPreview(reading);
    const co::SaveWindow::PreviewPlaces pl = w.Places();
    Check(reading.Find("Reading...") && reading.Find("Reading...")->y == pl.room, "preview: Reading... at the map's place");
    v.state = co::SavePreview::State::NoPreview;
    w.SetPreview(v);
    SelectionPainter no;
    w.DrawPreview(no);
    Check(no.Find("No preview for this file.") != nullptr, "preview: a file without one says so");
    v.state = co::SavePreview::State::Ready;
    v.city = "Thebes";
    v.level = "Zeus and Europa, mission 7";
    v.date = "Jan 1250 BC";
    v.population = "7,339";
    v.funds = "-25";
    v.map = co::PixelsRef{map, 4, 3};
    w.SetPreview(v);
    SelectionPainter ready;
    w.DrawPreview(ready);
    const Drawn *city = ready.Find("Thebes"), *level = ready.Find("Zeus and Europa, mission 7"),
                *date = ready.Find("Jan 1250 BC"), *pop = ready.Find("Population:"), *funds = ready.Find("Funds:"),
                *pv = ready.Find("7,339"), *fv = ready.Find("-25");
    Check(city && level && date && city->y == pl.city && level->y == pl.city + 28 && date->y == pl.city + 52 &&
              city->font == co::Font::Gold,
          "preview: the city (gold), the level and the date, in that order");
    Check(pop && funds && pv && fv && pop->y == pl.table && funds->y == pl.table + 24 && pop->x == funds->x &&
              pv->x == fv->x && pv->x > pop->x,
          "preview: population and funds: labels flush left, numbers flush left after them");
    Check(ready.pixels.size() == 3 && ready.pixels[0].x == pl.roomX + 113 && ready.pixels[0].y == pl.room + 113 &&
              ready.pixels[1].x == ready.pixels[2].x && pop->x == ready.pixels[1].x + 2 + 6,
          "preview: the map centred in its room, the icons before the labels");
    const int bottom = co::SaveWindow::kY + co::SaveWindow::kH - 41;
    co::SaveWindow s = Make(co::SaveMode::Save, "Athens");
    s.SetTexts(t);
    Check(s.Places().table + 2 * 24 <= bottom - 8 && w.Places().table + 2 * 24 <= bottom - 8,
          "preview: the funds' line clear of the buttons in both layouts");
    w.MouseDown(RowX(), RowY(0), 1000); // a file the game cannot open: no preview
    SelectionPainter bad;
    w.DrawPreview(bad);
    Check(bad.texts.empty() && bad.pixels.empty(), "preview: none for a file the game cannot open");
}

} // namespace

// Our texts longer than the English: all in their places, and the wider buttons are where they are drawn.
void LongerTexts()
{
    const longer::Language language;
    for (const int more : {0, 30, 100, 300}) {
        const auto L = [more](const char *t) { return longer::Longer(t, more); };
        for (const co::SaveMode mode : {co::SaveMode::Save, co::SaveMode::Load, co::SaveMode::Delete}) {
            const std::string name = "longer by " + std::to_string(more) + "%, mode " + std::to_string(static_cast<int>(mode));
            co::SaveWindow w = Make(mode, "A new one");
            co::SaveTexts t;
            for (int k = 0; k < 3; ++k) {
                t.title[k] = L("Loading an adventure");
            }
            t.action[0] = L("Save");
            t.action[1] = L("Load");
            t.action[2] = L("Delete");
            t.cancel = L("Cancel");
            t.sortNewest = L("Sort: newest first");
            t.sortName = L("Sort: by name");
            t.exportAction = L("Export for the original game");
            t.filter = L("Type to filter the files by their names");
            t.newFile = L("A new file, which is not in the list yet");
            t.saved = L("Saved: {0}");
            t.notOpenable = L("This save cannot be opened by the game");
            t.reading = L("Reading the preview of this save");
            t.noPreview = L("There is no preview of this save here");
            t.population = L("Population of the city");
            t.funds = L("Funds");
            w.SetTexts(t);
            w.SetExport(co::SaveExport{true, true, ""});
            bool inPlace = true;
            const auto look = [&](co::SavePreview::State state) {
                co::SavePreview v;
                v.state = state;
                v.city = "Athens";
                v.population = "12,345";
                v.funds = "1,234,567";
                w.SetPreview(v);
                FakePainter p;
                w.Draw(p, 0);
                w.DrawPreview(p);
                std::vector<longer::Drawn> texts;
                for (const auto &o : p.texts) {
                    texts.push_back({o.text, o.x, o.y, 7 * static_cast<int>(o.text.size())});
                }
                inPlace = longer::InPlace(texts, p.bars, co::SaveWindow::kX, co::SaveWindow::kX + co::SaveWindow::kW,
                                          name.c_str()) && inPlace;
                return p;
            };
            look(co::SavePreview::State::None);
            if (mode != co::SaveMode::Save) {
                w.MouseDown(RowX(), RowY(1), 1000);
                w.MouseUp(RowX(), RowY(1));
                w.Take();
            }
            look(co::SavePreview::State::Reading);
            look(co::SavePreview::State::NoPreview);
            const FakePainter p = look(co::SavePreview::State::Ready);
            Check(inPlace, (name + ": every text of the save window in its place").c_str());
            std::vector<longer::Bar> bottom;
            for (const auto &b : p.bars) {
                if (b.y > kButtonsY - 20) bottom.push_back(b);
            }
            const longer::Bar cancel = bottom.back(), sort = bottom.front();
            Check(bottom.size() == (mode == co::SaveMode::Load ? 4u : 3u) && (more != 0 || (cancel.w == 96 && sort.w == 176)) &&
                      (more == 0 || sort.w > 176 || mode == co::SaveMode::Load),
                  (name + ": the buttons, as wide as their texts need").c_str());
            w.MouseDown(sort.x + sort.w - 2, kButtonsY, 5000);
            w.MouseUp(sort.x + sort.w - 2, kButtonsY);
            const bool sorted = w.Take().kind == co::SaveRequest::SortChanged;
            w.MouseDown(cancel.x + 2, kButtonsY, 9000);
            w.MouseUp(cancel.x + 2, kButtonsY);
            Check(sorted && w.Take().kind == co::SaveRequest::Close, (name + ": a click at a button's edge as drawn").c_str());
        }
    }
}

// The Save window's list by the keyboard past a row the game cannot open and past two files of one name; a double click on
// such a row; no blank at the start of a name, wherever the caret came from.
void SaveListKeys()
{
    sf::Entry closed = File("Closed", 80, false), ours = File("Twice", 70), theirs = File("Twice", 60);
    ours.real = L"Twice.svx";
    ours.shownFile = ours.gameFile = "Twice.svx";
    const std::vector<sf::Entry> files = {File("Athens", 90), closed, ours, theirs, File("Sparta", 50)};
    co::SaveWindow w = Make(co::SaveMode::Save);
    w.Open(co::SaveMode::Save, files, sf::Order::Newest, "Athens");
    Check(w.Selected() == 0, "save by keys: starts at the file of the name");
    const auto walk = [&](int vk, int steps) {
        std::string rows;
        for (int i = 0; i < steps; ++i) {
            w.Key(vk, false);
            rows += static_cast<char>('0' + w.Selected());
        }
        return rows;
    };
    Check(walk(VK_DOWN, 5) == "12344", "save by keys: Down goes through every row to the last");
    Check(w.BoxText() == "Sparta", "save by keys: ... the name of the row it stands on");
    Check(walk(VK_UP, 5) == "32100", "save by keys: Up goes back through every row, also two of one name");
    Check(w.BoxText() == "Athens", "save by keys: ... and the name with it");
    walk(VK_DOWN, 1);
    Check(w.Selected() == 1 && w.BoxText() == "Athens", "save by keys: a row the game cannot open: the name stays");
    w.Key(VK_RETURN, false);
    Check(w.Take().kind == co::SaveRequest::None, "save by keys: ... Enter saves nothing on it");
    walk(VK_DOWN, 1);
    w.Key(VK_RETURN, false);
    co::SaveRequest r = w.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.shown == "Twice" && r.name == "Twice", "save by keys: over one of two of a name");
    w.Char('x');
    Check(w.Selected() == -1 && w.BoxText() == "Twicex", "save by keys: a letter typed after it: a new name");

    w.Open(co::SaveMode::Save, files, sf::Order::Newest, "New name");
    for (unsigned at : {1000u, 1100u}) {
        w.MouseDown(RowX(), RowY(1), at);
        w.MouseUp(RowX(), RowY(1));
    }
    Check(w.Take().kind == co::SaveRequest::None && w.BoxText() == "New name",
          "save by a double click on a row the game cannot open: nothing is saved");
    Check(w.Selected() == -1, "... and it is not selected, as the box has another name");
    w.MouseDown(RowX(), RowY(2), 3000);
    w.MouseUp(RowX(), RowY(2));
    Check(w.Selected() == 2 && w.BoxText() == "Twice", "a click on one of two files of a name: that one");
    w.MouseDown(RowX(), RowY(4), 5000);
    w.MouseUp(RowX(), RowY(4));
    w.MouseDown(RowX(), RowY(4), 5100);
    r = w.Take();
    Check(r.kind == co::SaveRequest::Confirm && r.shown == "Sparta", "... on another row: over that file");

    w.Open(co::SaveMode::Save, files, sf::Order::Newest, "ab");
    w.Key(VK_HOME, false);
    w.Char(' ');
    Check(w.BoxText() == "ab" && w.Caret() == 0, "a blank before a name: not taken");
    w.Key(VK_END, false);
    w.Char(' ');
    w.Char('c');
    Check(w.BoxText() == "ab c", "... one inside it is");
    w.Key('A', true);
    w.Char(' ');
    w.Char('d');
    Check(w.BoxText() == "d", "... nor in place of the whole name");
}

int main()
{
    CutTexts();
    LongerTexts();
    Load();
    Save();
    Delete();
    SameName();
    Drawing();
    ExportTip();
    ExportMessage();
    Clipboard();
    OtherLetters();
    SaveListKeys();
    Preview();
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
