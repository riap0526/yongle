// Our Load / Save / Delete window (Yongle and Pericles), in place of the games' small file dialog: a list of the saves
// with a scroll bar (the wheel too), the file's name and when it was saved on the right (room for a preview later),
// a filter (Load, Delete) or the name (Save) above the list, a sort button and the action and Cancel buttons below.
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
    std::string saved;       // "Saved %s" (%s: the date and time)
    std::string notOpenable; // a listed file the game cannot be given (a '.' in the name, too long)
};

// What the window wants done (taken by the owner, see Take).
struct SaveRequest {
    enum Kind { None, Close, Confirm, Delete, SortChanged } kind = None;
    SaveMode mode = SaveMode::Load;
    std::string name; // Confirm: the name (no extension); Delete: the file's own name (with its extension)
};

class SaveWindow {
public:
    // Layout (window coordinates, see the header).
    static constexpr int kX = -80, kY = -48, kW = 800, kH = 576;
    static constexpr int kRowH = 20;

    using TimeText = std::string (*)(uint64_t written); // the date and time shown for a file

    void SetTexts(SaveTexts t) { texts_ = std::move(t); }
    void SetTimeText(TimeText f) { timeText_ = f; }
    // Typable characters and the longest name (core/options/save_files).
    void SetNameRules(const save_files::ExtraLetters &extra, unsigned acp, int maxLength);

    // Opens in a mode with the saves folder's files (already listed), sorted by order. name: Save's starting name.
    void Open(SaveMode mode, std::vector<save_files::Entry> files, save_files::Order order, const std::string &name);
    // The files again (after a delete); the selection stays on the same name when it is still there.
    void SetFiles(std::vector<save_files::Entry> files);
    // The list scrolled to start at row first (as far as it goes), the selected row still shown: opened again after a
    // declined save, the list stays where the player left it.
    void ShowFrom(int first);
    // A line in place of the title until the next key or click (a file not there, a delete that did not happen).
    void ShowMessage(const std::string &text) { message_ = text; }
    // The font of that line (the game's own dialog shows its message in red, or in its title font).
    void SetMessageFont(Font f) { messageFont_ = f; }

    SaveMode Mode() const { return mode_; }
    save_files::Order Order() const { return order_; }
    const std::string &BoxText() const { return box_; }
    int Selected() const { return selected_; } // an index into the shown rows, or -1
    const save_files::Entry *SelectedEntry() const;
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
    void Key(int vk, bool ctrl);
    void Char(unsigned char c);

    // What the window wants done, once (None when nothing).
    SaveRequest Take();

    // nowMs: the text cursor blinks (shown for 530 ms, hidden for 530 ms; shown again at each Touch).
    void Draw(Painter &p, unsigned nowMs = 0);
    void Touch(unsigned nowMs) { caretMs_ = nowMs; } // a key or a click: the cursor shown from now

private:
    enum class Hit { None, Box, Clear, Row, ArrowUp, ArrowDown, Track, Thumb, Sort, Action, Cancel };
    struct HitAt {
        Hit hit = Hit::None;
        int row = -1;   // Row: the shown row
        int above = 0;  // Track: -1 above the thumb, 1 below
    };

    HitAt At(int x, int y) const;
    void Refilter();          // shown_ from files_ and the filter
    void Select(int row);     // -1: none; also Save's name
    void ScrollTo(int row);   // the row in view
    void SetFirst(int first);
    int MaxFirst() const;
    int ThumbY() const;
    bool ActionEnabled() const;
    void DoAction();
    void ToggleSort();
    void Request(SaveRequest::Kind kind, std::string name = std::string());
    void Edit(); // after the box changed: Load / Delete filter, Save picks a file of that name
    bool BoxFocus() const { return true; }

    SaveTexts texts_;
    TimeText timeText_ = nullptr;
    Font messageFont_ = Font::Disabled;
    save_files::ExtraLetters extra_;
    unsigned acp_ = 0;
    int maxLength_ = save_files::kMaxName;

    SaveMode mode_ = SaveMode::Load;
    save_files::Order order_ = save_files::Order::Newest;
    std::vector<save_files::Entry> files_; // sorted
    std::vector<int> shown_;               // indexes into files_ that the filter holds
    std::string box_;                      // the filter (Load, Delete) or the name (Save)
    size_t caret_ = 0;
    int selected_ = -1, first_ = 0;
    std::string message_;
    HitAt hover_, pressed_;
    bool dragging_ = false;
    int dragOffset_ = 0;
    int lastClickRow_ = -1;
    unsigned lastClickMs_ = 0;
    unsigned caretMs_ = 0;
    SaveRequest request_;
};

} // namespace core::options
