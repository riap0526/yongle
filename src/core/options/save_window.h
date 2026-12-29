// Our Load / Save / Delete window (Yongle and Pericles), in place of the games' small file dialog: a list of the saves
// with a scroll bar (the wheel too), the file's name and when it was saved on the right (room for a preview later),
// a filter (Load, Delete) or the name (Save) above the list, a sort button and the action and Cancel buttons below;
// in Load, for a file the owner offers it for, an export button before the action button (SetExport).
// Laid out in the options window's coordinates (the game's 640 x 480 dialog origin), larger than it: 800 x 576
// starting 80 left of and 48 above that origin, so it fits a 1024 x 768 screen.
//
// The window only chooses a file and a name: what it wants done is taken by its owner (core/options/save_host), which
// hands reading and saving to the game's own functions and deletes into the Recycle Bin. Nothing here knows a game:
// the owner gives the files (core/options/save_files), the texts and the rules for names.
//
// Threads: one (the game thread in the DLL): input, Draw.
#pragma once

#include <string>
#include <vector>

#include "core/options/save_files.h"
#include "core/options/window.h"

namespace core::options {

enum class SaveMode { Save = 0, Load = 1, Delete = 2 }; // the games' own numbers for their dialog's modes

// The window's texts (the titles are the game's own; the rest are ours and the same in both games).
struct SaveTexts {
    std::string title[3];    // by SaveMode
    std::string missing;     // a file that is not there any more (the game's own "File does not exist")
    std::string action[3];   // the action button by SaveMode: Save, Load, Delete
    std::string cancel;      // Cancel
    std::string sortNewest;  // the sort button while the newest are first
    std::string sortName;    // ... while sorted by name
    std::string filter;      // the empty filter box's hint
    std::string newFile;     // Save: the name in the box is not a file yet
    std::string saved;       // "Saved {0}" ({0}: the date and time)
    std::string notOpenable; // a listed file the game cannot be given (a '.' in the name, too long)
    std::string reading;     // the preview of the selected file is taking long
    std::string noPreview;   // the selected file has no preview
    std::string population;  // the preview's labels before the numbers
    std::string funds;
    std::string exportAction; // the export button (Load only, for a file the owner offers it for)
};

// The export button for the selected file (Load only), as the owner has it now: shown, usable, and why not (a
// tooltip on the button).
struct SaveExport {
    bool offered = false;
    bool enabled = false;
    std::string note;
};

// RGB565 pixels (0xf81f transparent), owned by the caller.
struct PixelsRef {
    const uint16_t *px = nullptr;
    int w = 0, h = 0;
};

// The selected file's preview, as the owner has it now (core/options/save_preview_loader).
struct SavePreview {
    enum class State { None, Reading, NoPreview, Ready } state = State::None;
    std::string city, level, date, population, funds; // Ready: the lines ("" left out)
    PixelsRef map;                                    // Ready: the minimap with its line around it (none: no map)
};

// The clipboard as UTF-16 text (the owner's Win32 one; the offline test's fake). get: "" when there is no text.
struct Clipboard {
    std::wstring (*get)() = nullptr;
    void (*set)(const std::wstring &text) = nullptr;
};

// What the window wants done (taken by the owner, see Take).
struct SaveRequest {
    enum Kind { None, Close, Confirm, Delete, SortChanged, Export } kind = None;
    SaveMode mode = SaveMode::Load;
    // Confirm, Export: the name for the game (no extension). Confirm in Save: "" when the name is not the one of a file
    // in the list; the owner finds the game's name for it.
    std::string name;
    std::string shown; // Confirm in Save: the name in the box (UTF-8)
    std::string file;  // Confirm in Load, Export: the chosen file for the game (with its extension)
    std::wstring real; // Confirm in Load, Export, Delete: the chosen file's own name
};

class SaveWindow {
public:
    // Layout (window coordinates, see the header).
    static constexpr int kX = -80, kY = -48, kW = 800, kH = 576;
    static constexpr int kRowH = 20;

    using TimeText = std::string (*)(uint64_t written); // the date and time shown for a file

    SaveWindow();
    void SetTexts(SaveTexts t) { texts_ = std::move(t); }
    void SetTimeText(TimeText f) { timeText_ = f; }
    // Typable characters, the longest name, and how long one that the game knows by another may be (0: none can be;
    // core/options/save_files).
    void SetNameRules(const save_files::ExtraLetters &extra, unsigned acp, int maxLength, int standInRoom);
    void SetClipboard(Clipboard c) { clipboard_ = c; }
    // The icons before the preview's population and funds (none: left out).
    void SetIcons(PixelsRef population, PixelsRef funds)
    {
        populationIcon_ = population;
        fundsIcon_ = funds;
    }
    void SetPreview(SavePreview p) { preview_ = std::move(p); }
    void SetExport(SaveExport e) { export_ = std::move(e); }
    const SaveExport &Export() const { return export_; }

    // Opens in a mode with the saves folder's files (already listed), sorted by order. name: Save's starting name (UTF-8).
    void Open(SaveMode mode, std::vector<save_files::Entry> files, save_files::Order order, const std::string &name);
    // The files again (after a delete); the selection stays on the same name when it is still there.
    void SetFiles(std::vector<save_files::Entry> files);
    // The list scrolled to start at row first (as far as it goes), the selected row still shown: opened again after a
    // declined save, the list stays where the player left it.
    void ShowFrom(int first);
    // The row of this file (its own name with its extension) selected, when it is shown (opened again after an
    // export: the same file).
    void SelectFile(const std::wstring &real);
    // A line in place of the title until the next key or click (a file not there, a delete that did not happen).
    void ShowMessage(const std::string &text) { message_ = text; }
    // The font of that line (the game's own dialog shows its message in red, or in its title font).
    void SetMessageFont(Font f) { messageFont_ = f; }
    // What an export did, below the preview until the next key or click; the title stays. failed: in the font of a
    // button that does nothing.
    void ShowExportMessage(const std::string &text, bool failed)
    {
        exportMessage_ = text;
        exportFailed_ = failed;
    }

    SaveMode Mode() const { return mode_; }
    save_files::Order Order() const { return order_; }
    std::string BoxText() const; // UTF-8
    int Selected() const { return selected_; } // an index into the shown rows, or -1
    const save_files::Entry *SelectedEntry() const;
    // Save: a file of the selected one's name that cannot be read. A save would take its place: none is made under that
    // name, and this file is the one shown on the right. nullptr: none.
    const save_files::Entry *InTheWay() const;
    // The file shown on the right: that one, else the selected one.
    const save_files::Entry *ShownEntry() const;
    int RowCount() const { return static_cast<int>(shown_.size()); }
    const save_files::Entry &Row(int i) const { return files_[shown_[i]]; }
    int FirstRow() const { return first_; }
    static int VisibleRows();

    // Input (window coordinates). nowMs: for the double click (the game window gets no double-click messages).
    void MouseMove(int x, int y);
    void MouseDown(int x, int y, unsigned nowMs);
    void MouseUp(int x, int y);
    void Wheel(int notches); // > 0: up
    void RightClick();        // closes, as the games' dialogs
    // ctrl: Ctrl held without Alt (Ctrl+Alt is AltGr on many keyboards: its letters are typed, not shortcuts). In the
    // box: Ctrl+A selects all of it; Ctrl+C or Ctrl+Insert copies the selection, Ctrl+X or Shift+Delete cuts it,
    // Ctrl+V or Shift+Insert pastes (each character as the box takes one from an input method).
    void Key(int vk, bool ctrl, bool shift = false);
    void Char(unsigned char c);
    // From an input method: finished text at the caret, as much of it as the box takes; and the text still being
    // composed ("" none), which is only shown there (cursor: where in it, in UTF-16 units). The first of it takes the
    // place of selected text, as a typed letter does. Type: true when the box took all of the text; it takes none while a
    // button that acts on the selected file is held down, because the filter could select another file.
    bool Type(const std::wstring &text);
    void Compose(const std::wstring &text, size_t cursor);
    // Whether a click there finishes the text being composed. A click acts on what the player sees: where the finished
    // text would first change the list under the mouse, or which file the button is for, it is dropped instead.
    bool ClickFinishes(int x, int y) const;
    // Where the text being composed starts in the box as last drawn: the box's top and height.
    struct BoxPlace {
        int x, y, h;
    };
    BoxPlace TextPlace() const;
    bool HasSelection() const { return selFrom_ < selTo_; }
    size_t Caret() const { return caret_; }

    // What the window wants done, once (None when nothing).
    SaveRequest Take();

    // nowMs: the text cursor blinks (shown for 530 ms, hidden for 530 ms; shown again at each Touch).
    void Draw(Painter &p, unsigned nowMs = 0);
    // The preview on the right (SetPreview), drawn after Draw (the owner guards it on its own).
    void DrawPreview(Painter &p);
    // Why the export button does nothing, beside the cursor while it is on the button: over all the rest, so last.
    void DrawTooltip(Painter &p, unsigned nowMs);
    // Where the preview's parts go (window coordinates), for the offline test.
    struct PreviewPlaces {
        int room = 0;     // the minimap's room's top (kMapRoom square, centred on the right side)
        int city = 0;     // the city's line's top; the level and the date follow
        int table = 0;    // the population's line's top; the funds' follows
        int roomX = 0;
    };
    PreviewPlaces Places() const;
    static constexpr int kMapRoom = 230; // the largest map (228 x 227) and its line
    void Touch(unsigned nowMs) { caretMs_ = nowMs; } // a key or a click: the cursor shown from now

private:
    enum class Hit { None, Box, Clear, Row, ArrowUp, ArrowDown, Track, Thumb, Sort, Action, Cancel, Export };
    struct HitAt {
        Hit hit = Hit::None;
        int row = -1;   // Row: the shown row
        int above = 0;  // Track: -1 above the thumb, 1 below
    };

    HitAt At(int x, int y) const;
    void Refilter();          // shown_ from files_ and the filter
    void ClickRow(int row);
    // Selects a row; when saving, with its name in the box if it can be saved over. By the keyboard every row can be
    // passed: one the game cannot open is selected too then, and Save is off on it.
    void Select(int row);     // -1: none; also Save's name
    void ScrollTo(int row);   // the row in view
    void SetFirst(int first);
    int MaxFirst() const;
    int ThumbY() const;
    bool ActionEnabled() const;
    bool ExportShown() const;
    void MeasureButtons(Painter &p);
    int ExportX() const;
    int ActionX() const;
    int CancelX() const;
    void DoAction();
    void DoExport();
    void ToggleSort();
    void ClearMessages();
    void Request(SaveRequest::Kind kind);
    void RequestFile(SaveRequest::Kind kind); // ... of the selected row
    std::wstring SelectedReal() const;        // "" none
    void SelectReal(const std::wstring &real); // the row of this file, or none; not scrolled to
    void Edit(); // after the box changed: Load / Delete filter, Save picks a file of that name
    bool BoxFocus() const { return true; }
    void Deselect() { selFrom_ = selTo_ = 0; }
    std::string Part(size_t from, size_t to) const; // the box's characters [from, to), UTF-8
    bool Insert(unsigned char c); // a typed character at the caret, when the box takes it
    bool InsertLetter(char32_t c); // ... one that did not come from the keyboard alone
    size_t InsertText(const std::wstring &text); // how many characters of it
    bool EraseSelection(); // true when there was one (the caret where it started)
    void Copy();
    void Paste();

    SaveTexts texts_;
    TimeText timeText_ = nullptr;
    Font messageFont_ = Font::Disabled;
    save_files::ExtraLetters extra_;
    unsigned acp_ = 0;
    int maxLength_ = save_files::kMaxName, standInRoom_ = 0;

    SaveMode mode_ = SaveMode::Load;
    save_files::Order order_ = save_files::Order::Newest;
    std::vector<save_files::Entry> files_; // sorted
    std::vector<int> shown_;               // indexes into files_ that the filter holds
    std::u32string box_;                   // the filter (Load, Delete) or the name (Save), a character each
    size_t caret_ = 0;
    std::u32string composed_; // shown at the caret, not in box_
    size_t composedCaret_ = 0;
    int composedX_ = kNotDrawn; // where it starts, at the last Draw
    static constexpr int kNotDrawn = -0x10000;
    size_t selFrom_ = 0, selTo_ = 0; // the box's selected text [selFrom_, selTo_) (none when equal)
    Clipboard clipboard_;
    PixelsRef populationIcon_, fundsIcon_;
    SavePreview preview_;
    SaveExport export_;
    // The bottom buttons' widths, from their texts at the last Draw.
    int exportW_ = 240, sortW_, actionW_, cancelW_;
    int selected_ = -1, first_ = 0;
    std::string message_, exportMessage_;
    bool exportFailed_ = false;
    HitAt hover_, pressed_;
    int mouseX_ = 0, mouseY_ = 0;
    bool onTip_ = false;    // the cursor was on the button at the last DrawTooltip, since tipMs_
    unsigned tipMs_ = 0;
    bool dragging_ = false;
    int dragOffset_ = 0;
    int lastClickRow_ = -1;
    unsigned lastClickMs_ = 0;
    unsigned caretMs_ = 0;
    SaveRequest request_;
};

} // namespace core::options
