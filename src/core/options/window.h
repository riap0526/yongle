// The options window: one window in the game's own style that
// takes the place of the original Options menu. Pages (tabs) hold categories (the list on the left; a page with a
// single unnamed category has no list), categories hold rows. Changes are drafts until Apply or OK; Cancel drops
// them. Everything is laid out in window coordinates (640 x 480, the size of the game's dialogs) and drawn through
// a Painter, which the game layer implements with the game's own drawing functions and art, so nothing here knows a
// game (and the offline test draws with a fake one).
//
// Threads: one thread only (the game thread in the DLL): Open, input, Tick, Draw.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace core::options {

constexpr int kWidth = 640, kHeight = 480;

// What a text is for and what it sits on: a game whose fonts are made for a light or a dark ground (Zeus's) gives
// each its own font; a game with one set (Emperor's white and gold on brown) gives Label the Normal font and Accent
// and Value the Gold one.
enum class Font {
    Normal,   // on a light ground: text buttons, the text of the "keep this setting?" box
    Gold,     // emphasis on a light ground: the selected tab and category, the "keep this setting?" title
    Title,    // the window's title
    Small,    // tooltips
    Disabled, // red, the same size as Normal: a button that does nothing now, the "*" of a restart row and the
              // tooltip's restart line
    MenuItem,      // a menu's button text (core/options/menu MenuLook; Yongle: Normal)
    MenuItemHover, // ... of the button under the mouse
    Label,    // on the dark ground of the list: the rows' names
    Unavailable, // ... a row the game cannot open, the size of the names (a dark or a red font)
    Accent,   // emphasis on the dark ground: section titles, a slider's number, the line under Key rows
    Value,    // in a strip: a choice's value, a key
    SideLabel,  // below the side panel (core/ui/side_extras), on its dark ground: the words
    SideValue,  // ... the numbers
    SideButton, // ... on its text buttons
    SideRowName,  // ... the rows under them (core/ui/side_rows), in the side panel's own small letters: the names
    SideRowValue, // ... the values
    SideRowWarning, // ... what is wrong
};

enum class Arrow { Left, Right, Up, Down };
enum class ArrowState { Normal, Hover, Pressed };

// What the window draws (window coordinates; the game layer adds the window's position). Sizes are the art's.
class Painter {
public:
    virtual ~Painter() = default;
    virtual void Panel(int x, int y, int w, int h) = 0;        // the dialog frame with parchment (16 px tiles)
    virtual void Inset(int x, int y, int w, int h) = 0;        // a sunken box (16 px tiles)
    virtual void ButtonBar(int x, int y, int w, int style) = 0; // a text button's bar, 25 high (style 0 / 1)
    virtual void Frame(int x, int y, int w, int h) = 0;        // the frame around the button under the mouse
    virtual void Strip(int x, int y, int w) = 0;               // a strip 20 high (choice values, slider tracks)
    virtual void Check(int x, int y, bool on) = 0;             // 16 x 16
    virtual void ArrowButton(int x, int y, Arrow a, ArrowState s) = 0; // 24 x 24 round arrow
    virtual void Knob(int x, int y) = 0;                       // the slider's knob, kKnobSize square
    virtual void Thumb(int x, int y) = 0;                      // the scroll bar's thumb, 26 x 26
    virtual void Line(int x, int y, int w) = 0;                // a thin line, 3 high
    virtual void Text(const char *utf8, int x, int y, Font f) = 0; // top of the letters at y
    virtual int TextWidth(const char *utf8, Font f) = 0;
    virtual void TipBox(int x, int y, int w, int h) = 0;       // the tooltip's box (edge and fill)
    // A file's name (UTF-8) as it is, every character drawn (a game whose text drawing turns some character into another,
    // as Zeus's '_' into a space, draws those itself), also those the game's fonts do not have (core/lang/name_text.h),
    // and its width measured the same way. name: all of the whole name, or a part of it, which looks as it does there.
    virtual void NameText(const std::string &name, const std::string &whole, int x, int y, Font f)
    {
        (void)whole;
        Text(name.c_str(), x, y, f);
    }
    virtual int NameTextWidth(const std::string &name, const std::string &whole, Font f)
    {
        (void)whole;
        return TextWidth(name.c_str(), f);
    }
    // The text cursor in a box, as the game's own text boxes draw it: a short line under where the next letter of text
    // drawn at (x, y) in font f goes, drawn by the program. A painter without one draws none.
    virtual void Caret(int x, int y, Font f) { (void)x, (void)y, (void)f; }
    // RGB565 pixels, w x h with a row every `stride`, their top left at (x, y); 0xf81f is left out (transparent). The
    // save window's minimap and icons. A painter without one draws none.
    virtual void Pixels(int x, int y, int w, int h, const uint16_t *px, int stride)
    {
        (void)x, (void)y, (void)w, (void)h, (void)px, (void)stride;
    }
    // A text of ours that was longer than its place (core/options/fit.h Text): whole, as it is drawn, the room in pixels.
    // Only the painter that measures for a language's check listens (core/options/language_check.h).
    virtual void WasCut(const std::string &whole, const std::string &shown, int room, Font f)
    {
        (void)whole, (void)shown, (void)room, (void)f;
    }
    // The highlight behind selected text in a box, drawn before the text. A painter without one draws none.
    virtual void Selection(int x, int y, int w, int h) { (void)x, (void)y, (void)w, (void)h; }
};

constexpr int kKnobSize = 16;

// A text in lines no wider than maxW, broken at spaces and at each '\n'.
std::vector<std::string> WrapText(Painter &p, const std::string &text, int maxW, Font f);
// A tooltip beside the cursor, where Emperor places the game's own; kept within the window it is for (x0, y0 to x1, y1).
// red: its first lines, in the font that stands out ("" none).
struct TipRoom {
    int x0, y0, x1, y1;
};
void DrawTip(Painter &p, const std::string &red, const std::string &text, int mouseX, int mouseY, const TipRoom &room);

// How a row reads and changes its value. get: the value in effect; set: called by Apply (only when the draft
// differs). Check: 0 / 1; Choice: the index; Slider: the number (autoValue below min means "automatic").
struct Value {
    int (*get)(const void *ctx) = nullptr;
    void (*set)(const void *ctx, int value) = nullptr;
    const void *ctx = nullptr;
};

enum class Kind {
    Header,      // a section title between two lines
    Check,       // a checkbox before the label
    Choice,      // label left, the value between two arrows on the right
    Slider,      // label on the first line; the number left on the second, then the slider
    CheckSlider, // a checkbox before the label on the first line (toggle), the slider on the second (value)
    Key,         // label left, two key strips on the right: value the first key, toggle the alternative (KeyCode,
                 // 0 none); a click waits for a new key (Backspace leaves it empty)
    Button,      // label left, a text button on the right (press); note's lines under them in red
    Text,        // label: a line to read (the owner breaks its text: WrapText with Window::kTextLineW)
    Columns,     // column titles over Key rows: label left, rightLabel / rightLabel2 over the keys, a line under
};

// A key with its modifiers as a row's value: vk | mods << 16 (core/ui/hotkey.h kMod*); 0: none.
inline int KeyCode(unsigned vk, unsigned mods)
{
    return static_cast<int>(vk | mods << 16);
}

struct Row {
    Kind kind = Kind::Header;
    std::string id;    // for shownIf (may be empty)
    std::string label; // UTF-8
    std::string help;  // the tooltip ("" none; '\n' starts a new line)
    Value value;
    Value toggle;      // CheckSlider: the checkbox
    int defaultValue = 0, defaultToggle = 0;
    int min = 0, max = 100, step = 1;      // Slider
    int (*maxNow)() = nullptr;             // Slider: the largest value that has an effect now (nullptr: max)
    bool hasAuto = false;                  // Slider: one step below min means automatic, shown as Texts::automatic
    std::string unit;                      // Slider: after the number ("%")
    std::vector<std::string> choices;      // Choice: shown values
    std::vector<std::string> choiceHelp;   // Choice: the tooltip of each value ("" or missing: none; '\n' breaks)
    std::vector<bool> choiceRestart;       // Choice: values that take effect after a restart (their tooltip starts
                                           // with the red line; missing: none)
    std::string shownIfId;                 // shown only while the row with this id (same page) ...
    int shownIfValue = 0;                  // ... has this draft value
    bool restart = false;                  // takes effect after a restart: a red "*" after the label
    bool relayout = false;                 // the screen is laid out again: Apply asks to keep it (15 s, else reverts)
    std::string button;                    // Button: the button's text
    void (*press)() = nullptr;             // Button: at a click, at once (no draft; Apply and the like do not touch it)
    std::string (*note)() = nullptr;       // Button: asked while drawn; "" none, at most kNoteLines lines ('\n')
    std::string rightLabel, rightLabel2;   // Columns: the titles over the keys (first, alternative)
};

struct Category {
    std::string name; // "" on a page without a category list
    std::vector<Row> rows;
    std::string key = {}; // the name's key (core/lang/strings.h): the same in every language
};

struct Page {
    std::string name;
    std::vector<Category> categories;
};

enum class Action {
    None,
    Close,       // OK or Cancel: the window wants to close
    OpenHotkeys, // the Hotkeys button
};

// What the window shows around its pages: the options window, or the Hotkeys window (no Hotkeys button, no Apply).
struct Look {
    std::string title = "Options"; // the game layer sets its own (e.g. its product name and "options")
    bool hotkeysButton = true;
    bool applyButton = true;
    bool plainHeaders = false; // section titles in gold at the left, no lines (Augustus's hotkey list)
    bool okOnly = false;       // a window to read: only the OK button
    bool columnsAbove = false; // the Columns row's key titles above the list, always in sight (Augustus's); no label
};

// The texts of the buttons, of a wait for a key and of "keep this setting?" (the game layer gives them, so they sit with its other
// texts for players).
struct Texts {
    std::string pressKey = "Press a key";
    std::string notChanged = "Not changed.";
    std::string notUsable = "That key cannot be used here; try another one.";
    std::string inUse = "{0} is taken by \"{1}\"."; // the key, the other row's label
    std::string reserved = "The game keeps this key for itself; choose another one.";
    std::string clearHint = "Backspace: no key."; // shown while a key is awaited
    std::string keyTip = "Click to change; right-click to remove."; // the tooltip of a key box
    std::string keepTitle = "Keep this setting?";
    std::string keepCountdown = "The previous setting comes back in {0} s."; // seconds left
    std::string keep = "Keep", revert = "Revert";
    std::string defaults = "Restore defaults", cancel = "Cancel", ok = "OK", apply = "Apply", hotkeys = "Hotkeys";
    std::string automatic = "Auto"; // a slider's value below its smallest (Row::hasAuto)
};

class Window {
public:
    Window();
    void SetLook(Look look) { look_ = std::move(look); }
    void SetTexts(Texts texts) { texts_ = std::move(texts); }
    // A key the game itself uses: a sentence shown (not an error) when it is chosen; nullptr when none.
    void SetGameKeyNote(const char *(*note)(unsigned vk, unsigned mods)) { gameKeyNote_ = note; }
    // A key that cannot be chosen at all (kept by the game or by us): refused with Texts::reserved.
    void SetReservedKey(bool (*reserved)(unsigned vk, unsigned mods)) { reservedKey_ = reserved; }
    // Called after "keep this setting?" is answered with Keep (the owner saves then).
    void SetOnKept(void (*kept)()) { onKept_ = kept; }
    // Called when Apply has set its rows (the owner saves them then, once).
    void SetOnApplied(void (*applied)()) { onApplied_ = applied; }
    void SetPages(std::vector<Page> pages);
    // The red first line of a "*" row's tooltips (its name's and its values'), above the description.
    void SetRestartTip(std::string text) { restartTip_ = std::move(text); }
    // Reads every row's value into its draft and shows page / category.
    void Open(int page, int category);

    void MouseMove(int x, int y);
    Action MouseDown(int x, int y, unsigned nowMs);
    Action MouseUp(int x, int y);
    void Wheel(int notches); // > 0: up
    // A right click: on a key box it removes that key (in the draft) and returns true; elsewhere false (the owner
    // closes the window, as the game does with its dialogs).
    bool RightClick(int x, int y);
    // Windows virtual-key codes with the modifiers held (core/ui/hotkey.h kMod*): while a Key row waits, the new key
    // (Esc: not changed; a modifier alone: still waiting); otherwise Escape cancels, Enter is OK (or answers "keep
    // this setting?": Enter keeps, Escape reverts).
    Action Key(int vk, unsigned mods = 0);
    void Tick(unsigned nowMs); // held arrows repeat; the tooltip appears after a short pause, beside the cursor
    void Draw(Painter &p);

    bool WaitingForKey() const { return capture_ >= 0; }
    unsigned EndedWaitVk() const { return endedVk_; } // the key that ended the last wait (0 none)
    bool Confirming() const { return confirm_.pending; }
    // The window is being closed from outside (e.g. a right click): an unanswered "keep this setting?" reverts.
    void Closing();
    // After Tick: true once when the window wants to close (OK, then "keep this setting?" answered or timed out).
    bool TakeCloseRequest();

    bool Dirty() const;   // a draft differs from the value in effect (Apply is enabled)
    void Apply();         // sets the rows whose draft differs
    void Cancel();        // drafts back to the values in effect
    void RestoreDefaults(); // drafts of the current category to the defaults (Apply / OK still needed)

    // For an automatic run that looks at the windows: "keep this setting?" asked with nothing to put back.
    void AskForRun(unsigned nowMs);

    // For the check of a language: the first Key row waits for a key, with this line under the rows.
    void WaitForCheck(const std::string &note, bool error);

    // For tests and the game layer.
    size_t PageCount() const { return pages_.size(); }
    const std::vector<Category> &Categories(int page) const { return pages_[page].categories; }
    int PageIndex() const { return page_; }
    int CategoryIndex() const { return category_; }
    int FirstRow() const { return first_; }
    int MaxFirstRow();
    int Draft(int page, int category, int row) const;
    int DraftToggle(int page, int category, int row) const;
    bool TipShown() const { return tipShown_; }
    std::string TipText(); // what the tooltip shows now ("" none)

    // Layout (window coordinates), from the mockups.
    static constexpr int kTabY = 50, kContentY = 82, kContentH = 344, kButtonY = kHeight - 42;
    static constexpr int kCategoryX = 16, kCategoryW = 176, kListX = 196;
    // The width of a Text row on a page without a category list, with room for the scroll bar.
    static constexpr int kTextLineW = kWidth - 2 * 16 - 16 - 52;
    // The tooltip almost at once (the game's own show at once; a short pause keeps them from flashing while the mouse
    // crosses the rows).
    static constexpr int kTipDelayMs = 100, kRepeatDelayMs = 400, kRepeatMs = 60;

private:
    struct DraftValue {
        int value = 0, toggle = 0;
    };
    enum class Hit {
        None, Tab, CategoryButton, RowLabel, RowCheck, ArrowLess, ArrowMore, ChoiceValue, Track, ScrollUp, ScrollDown,
        ScrollTrack, Hotkeys, Defaults, CancelButton, Ok, ApplyButton, KeyStrip, KeyStrip2, Keep, Revert,
        RowButton,
    };
    struct Button {
        Hit hit;
        const char *label; // in texts_
        int x, w;
    };
    struct Confirm {
        bool pending = false;
        unsigned until = 0;
        bool closeAfter = false; // OK was pressed: close once answered
        struct Was {
            int page, category, row, value;
        };
        std::vector<Was> before;
    };
    struct Target {
        Hit hit = Hit::None;
        int index = 0; // tab, category or row (in the current category)
        bool operator==(const Target &o) const { return hit == o.hit && index == o.index; }
    };
    struct Placed {
        int row; // index in the category
        int y;   // top, window coordinates
    };

    Category &Current() { return pages_[page_].categories[category_]; }
    bool HasList() const;
    bool Shown(const Row &r) const;
    static int Height(const Row &r);
    int ContentX() const;
    int ContentW() const;
    bool Scrolls();
    int RowsHeight();   // the height the rows may take (less the note line under Key rows)
    bool HasKeyRows();  // the current category has Key rows (the note line under them)
    int Left() const;
    int Right();
    std::vector<int> VisibleRows();
    std::vector<Placed> Layout();
    void SliderGeometry(int rowY, int &arrowL, int &trackX, int &trackW, int &arrowR, int &y);
    int SliderMax(const Row &r) const;
    int SliderLow(const Row &r) const;
    void SetSliderFromX(int row, int x);
    void Step(int row, int dir);
    std::string ValueText(const Row &r, int v) const;
    Target HitTest(int x, int y);
    Action Activate(const Target &t, int x);
    void ScrollTo(int first);
    void Tabs(Painter &p);
    void MeasureBottom(Painter &p);
    void Bottom(Painter &p);
    int LabelRoom(const Row &r, int left, int right) const;
    void ColumnTitles(Painter &p, const Row &r, int right, int y, Font f);
    void Rows(Painter &p);
    void Scrollbar(Painter &p);
    void Tooltip(Painter &p);
    void TextButton(Painter &p, const char *label, int x, int y, int w, int style, Font f, bool hover);
    std::vector<Button> BottomButtons() const;
    void ConfirmBox(Painter &p);
    void Answer(bool keep);
    void KeyPressed(int vk, unsigned mods);
    std::string KeyText(int code) const;
    DraftValue &DraftOf(int row) { return drafts_[page_][category_][row]; }

    std::vector<Page> pages_;
    std::vector<std::vector<std::vector<DraftValue>>> drafts_;
    struct TabPos {
        int x, w;
    };
    std::vector<TabPos> tabs_;          // measured when drawn
    std::map<int, int> labelWidths_;    // row -> label width, measured when drawn
    int bottomW_[5];                    // the bottom buttons' widths, made for their labels when drawn
    int page_ = 0, category_ = 0, first_ = 0;
    int mouseX_ = -1, mouseY_ = -1;
    Target hover_, pressed_;
    unsigned pressedAt_ = 0, lastRepeat_ = 0, hoverSince_ = 0, now_ = 0;
    int dragRow_ = -1;
    bool dragThumb_ = false;
    Target tip_;           // what the tooltip is for (a row's label, check or choice)
    bool tipShown_ = false;
    std::string restartTip_;
    Look look_;
    Texts texts_;
    const char *(*gameKeyNote_)(unsigned, unsigned) = nullptr;
    bool (*reservedKey_)(unsigned, unsigned) = nullptr;
    void (*onKept_)() = nullptr;
    void (*onApplied_)() = nullptr;
    int capture_ = -1;          // the Key row (current category) waiting for a key
    int captureCol_ = 0;        // ... and which of its keys: 0 the first (value), 1 the alternative (toggle)
    unsigned endedVk_ = 0;
    std::string note_;          // under the rows: the last wait's result
    bool noteError_ = false;
    Confirm confirm_;
    bool closeRequest_ = false;
};

} // namespace core::options
