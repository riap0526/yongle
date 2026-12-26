#include "core/options/save_window.h"

#include "core/lang/strings.h"
#include "core/options/fit.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace core::options {
namespace {

namespace sf = core::options::save_files;
using W = SaveWindow;

// The parts, in window coordinates (see the header).
constexpr int kMargin = 24, kTile = 16;
constexpr int kBoxY = W::kY + 48, kBoxH = 32;
constexpr int kListX = W::kX + kMargin, kListY = W::kY + 92, kListW = 364, kListH = 432;
constexpr int kScrollX = kListX + kListW + 8, kScrollW = 32;
constexpr int kClearX = kScrollX, kClearW = 32;
constexpr int kRightX = kScrollX + kScrollW + 8, kRightW = W::kX + W::kW - kMargin - kRightX;
constexpr int kBottomY = W::kY + W::kH - 41, kButtonH = 25;
constexpr int kSortX = W::kX + kMargin, kSortW = 176, kButtonW = 96, kButtonGap = 8; // (wider: MeasureButtons)
constexpr int kButtonsRight = W::kX + W::kW - kMargin;
constexpr int kArrow = 24, kThumb = 26;
constexpr unsigned kDoubleClickMs = 500;
constexpr unsigned kBlinkMs = 530; // the text cursor's half period (Windows' default)
constexpr int kVkBack = 0x08, kVkReturn = 0x0d, kVkEscape = 0x1b, kVkPrior = 0x21, kVkNext = 0x22, kVkEnd = 0x23,
              kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28, kVkInsert = 0x2d,
              kVkDelete = 0x2e;
// The preview (right side): the file's name and time, the minimap's room, then the city, the level and the date
// centred, then the population and the funds with their icons. Save's right side starts lower (under its name box), so
// its name and time take less room there.
constexpr int kLine = 24, kCityLine = 28, kRoomGap = 8, kTableGap = 4, kIconGap = 6, kValueGap = 12;
constexpr int kNameTimeLoad = 70, kNameTimeSave = 60;

// The export button (Load): right-aligned before the action button, at most as wide as the room after the sort
// button.
constexpr int kExportMostW = kButtonsRight - 2 * (kButtonW + kButtonGap) - (kSortX + kSortW + kButtonGap);
constexpr int kExportLines = 2; // what an export did, below the preview, in at most this many lines

bool In(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

int BoxX(SaveMode m)
{
    (void)m;
    return kListX;
}

int BoxW(SaveMode m)
{
    return m == SaveMode::Save ? W::kW - 2 * kMargin : kListW;
}

bool SameName(const std::string &a, const std::string &b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        char x = a[i], y = b[i];
        x = (x >= 'A' && x <= 'Z') ? static_cast<char>(x - 'A' + 'a') : x;
        y = (y >= 'A' && y <= 'Z') ? static_cast<char>(y - 'A' + 'a') : y;
        if (x != y) {
            return false;
        }
    }
    return true;
}

// The text in lines no wider than the width, broken at spaces (a word wider than that is cut with "...").
std::vector<std::string> Wrap(Painter &p, const std::string &text, int width, Font f)
{
    std::vector<std::string> lines;
    std::string line;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find(' ', at);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string word = text.substr(at, end - at);
        at = end + 1;
        if (word.empty()) {
            continue;
        }
        const std::string longer = line.empty() ? word : line + " " + word;
        if (line.empty() || p.TextWidth(longer.c_str(), f) <= width) {
            line = longer;
        }
        else {
            lines.push_back(line);
            line = word;
        }
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

// The text cut to a width in every language, measured as it is drawn: a file's name (one byte a letter) or a text (UTF-8).
std::string Fit(Painter &p, const std::string &text, int width, Font f, bool name)
{
    const auto wide = [&](const std::string &s) {
        return name ? p.NameTextWidth(s.c_str(), f) : p.TextWidth(s.c_str(), f);
    };
    return fit::Cut(text, width, wide, name);
}

} // namespace

SaveWindow::SaveWindow() : sortW_(kSortW), actionW_(kButtonW), cancelW_(kButtonW) {}

int SaveWindow::CancelX() const
{
    return kButtonsRight - cancelW_;
}

int SaveWindow::ActionX() const
{
    return CancelX() - kButtonGap - actionW_;
}

int SaveWindow::ExportX() const
{
    return ActionX() - kButtonGap - exportW_;
}

// The buttons as wide as their labels need, together no wider than the window. The sort button has two labels in turn.
void SaveWindow::MeasureButtons(Painter &p)
{
    const std::string &newest = texts_.sortNewest, &name = texts_.sortName;
    std::vector<int> widths = {fit::Button(p, name, fit::Button(p, newest, kSortW, Font::Normal), Font::Normal),
                               fit::Button(p, texts_.action[static_cast<int>(mode_)], kButtonW, Font::Normal),
                               fit::Button(p, texts_.cancel, kButtonW, Font::Normal)};
    int room = kButtonsRight - kSortX - 2 * kButtonGap;
    if (ExportShown()) {
        const Font f = export_.enabled ? Font::Normal : Font::Disabled;
        const int want = (p.TextWidth(texts_.exportAction.c_str(), f) + 24 + kTile - 1) / kTile * kTile; // whole tiles
        widths.push_back(std::clamp(want, kButtonW, kExportMostW / kTile * kTile));
        room -= kButtonGap;
    }
    fit::Row(widths, room);
    sortW_ = widths[0];
    actionW_ = widths[1];
    cancelW_ = widths[2];
    exportW_ = widths.size() > 3 ? widths[3] : exportW_;
}

int SaveWindow::VisibleRows()
{
    return (kListH - 16) / kRowH;
}

void SaveWindow::SetNameRules(const sf::ExtraLetters &extra, unsigned acp, int maxLength)
{
    extra_ = extra;
    acp_ = acp;
    maxLength_ = maxLength;
}

void SaveWindow::Open(SaveMode mode, std::vector<sf::Entry> files, sf::Order order, const std::string &name)
{
    mode_ = mode;
    order_ = order;
    files_ = std::move(files);
    sf::Sort(files_, order_);
    box_ = mode == SaveMode::Save ? name.substr(0, static_cast<size_t>(std::max(0, maxLength_))) : std::string();
    caret_ = box_.size();
    Deselect();
    preview_ = SavePreview{};
    export_ = SaveExport{};
    ClearMessages();
    selected_ = -1;
    first_ = 0;
    hover_ = pressed_ = HitAt{};
    onTip_ = false;
    dragging_ = false;
    lastClickRow_ = -1;
    request_ = SaveRequest{};
    Refilter();
    if (mode == SaveMode::Save) {
        Edit();
    }
    else if (mode == SaveMode::Load) {
        for (int i = 0; i < RowCount(); ++i) { // the newest file the game can open, as the game's own default
            if (Row(i).openable) {
                Select(i);
                break;
            }
        }
    }
}

void SaveWindow::SetFiles(std::vector<sf::Entry> files)
{
    const sf::Entry *was = SelectedEntry();
    const std::string file = was ? was->file : std::string(); // the file: two extensions can share a name
    files_ = std::move(files);
    sf::Sort(files_, order_);
    Refilter();
    selected_ = -1;
    for (int i = 0; i < RowCount(); ++i) {
        if (!file.empty() && Row(i).file == file) {
            selected_ = i;
        }
    }
    SetFirst(first_);
}

const sf::Entry *SaveWindow::SelectedEntry() const
{
    return selected_ >= 0 && selected_ < RowCount() ? &Row(selected_) : nullptr;
}

void SaveWindow::Refilter()
{
    shown_.clear();
    const bool filter = mode_ != SaveMode::Save;
    for (size_t i = 0; i < files_.size(); ++i) {
        if (!filter || sf::Matches(files_[i].name, box_)) {
            shown_.push_back(static_cast<int>(i));
        }
    }
}

void SaveWindow::Select(int row)
{
    selected_ = (row >= 0 && row < RowCount()) ? row : -1;
    if (selected_ >= 0) {
        ScrollTo(selected_);
        if (mode_ == SaveMode::Save && Row(selected_).openable) { // a file to save over: its name in the box
            box_ = Row(selected_).name;
            caret_ = box_.size();
            Deselect();
        }
    }
}

void SaveWindow::Edit()
{
    if (mode_ == SaveMode::Save) {
        selected_ = -1; // the file of that name, if there is one (saving over it asks first, as the game does)
        for (int i = 0; i < RowCount(); ++i) {
            if (SameName(Row(i).name, box_)) {
                selected_ = i;
                ScrollTo(i);
            }
        }
        return;
    }
    const sf::Entry *was = SelectedEntry();
    const std::string file = was ? was->file : std::string(); // the file: two extensions can share a name
    Refilter();
    selected_ = -1;
    for (int i = 0; i < RowCount(); ++i) {
        if (!file.empty() && Row(i).file == file) {
            selected_ = i;
        }
    }
    if (selected_ < 0 && !box_.empty() && RowCount() > 0 && mode_ == SaveMode::Load) {
        selected_ = 0; // the first that holds the filter
    }
    SetFirst(0);
    if (selected_ >= 0) {
        ScrollTo(selected_);
    }
}

int SaveWindow::MaxFirst() const
{
    return std::max(0, RowCount() - VisibleRows());
}

void SaveWindow::SetFirst(int first)
{
    first_ = std::clamp(first, 0, MaxFirst());
}

void SaveWindow::ShowFrom(int first)
{
    SetFirst(first);
    if (selected_ >= 0) {
        ScrollTo(selected_);
    }
}

void SaveWindow::SelectFile(const std::string &file)
{
    for (int i = 0; i < RowCount(); ++i) {
        if (Row(i).file == file) {
            Select(i);
            return;
        }
    }
}

void SaveWindow::ScrollTo(int row)
{
    if (row < first_) {
        SetFirst(row);
    }
    else if (row >= first_ + VisibleRows()) {
        SetFirst(row - VisibleRows() + 1);
    }
}

int SaveWindow::ThumbY() const
{
    const int span = kListH - 60 - kThumb, maxFirst = MaxFirst();
    return kListY + 30 + (maxFirst > 0 ? first_ * span / maxFirst : 0);
}

SaveWindow::HitAt SaveWindow::At(int x, int y) const
{
    HitAt h;
    if (In(x, y, BoxX(mode_), kBoxY, BoxW(mode_), kBoxH)) {
        h.hit = Hit::Box;
    }
    else if (mode_ != SaveMode::Save && In(x, y, kClearX, kBoxY + 4, kClearW, kButtonH)) {
        h.hit = Hit::Clear;
    }
    else if (In(x, y, kListX, kListY + 8, kListW, VisibleRows() * kRowH)) {
        const int row = first_ + (y - kListY - 8) / kRowH;
        if (row < RowCount()) {
            h.hit = Hit::Row;
            h.row = row;
        }
    }
    else if (In(x, y, kScrollX + 4, kListY + 4, kArrow, kArrow)) {
        h.hit = Hit::ArrowUp;
    }
    else if (In(x, y, kScrollX + 4, kListY + kListH - 28, kArrow, kArrow)) {
        h.hit = Hit::ArrowDown;
    }
    else if (In(x, y, kScrollX + 3, ThumbY(), kThumb, kThumb)) {
        h.hit = Hit::Thumb;
    }
    else if (In(x, y, kScrollX, kListY + 30, kScrollW, kListH - 60)) {
        h.hit = Hit::Track;
        h.above = y < ThumbY() ? -1 : 1;
    }
    else if (In(x, y, kSortX, kBottomY, sortW_, kButtonH)) {
        h.hit = Hit::Sort;
    }
    else if (ExportShown() && In(x, y, ExportX(), kBottomY, exportW_, kButtonH)) {
        h.hit = Hit::Export;
    }
    else if (In(x, y, ActionX(), kBottomY, actionW_, kButtonH)) {
        h.hit = Hit::Action;
    }
    else if (In(x, y, CancelX(), kBottomY, cancelW_, kButtonH)) {
        h.hit = Hit::Cancel;
    }
    return h;
}

bool SaveWindow::ActionEnabled() const
{
    const sf::Entry *e = SelectedEntry();
    switch (mode_) {
    case SaveMode::Load: return e != nullptr && e->openable;
    case SaveMode::Delete: return e != nullptr;
    case SaveMode::Save: return sf::Openable(box_, maxLength_) && (e == nullptr || e->openable);
    }
    return false;
}

bool SaveWindow::ExportShown() const
{
    return mode_ == SaveMode::Load && export_.offered && SelectedEntry() != nullptr;
}

void SaveWindow::DoExport()
{
    if (!ExportShown() || !export_.enabled) {
        return;
    }
    Request(SaveRequest::Export, SelectedEntry()->name);
    request_.file = SelectedEntry()->file;
}

void SaveWindow::Request(SaveRequest::Kind kind, std::string name)
{
    request_.kind = kind;
    request_.mode = mode_;
    request_.name = std::move(name);
    request_.file.clear();
}

void SaveWindow::DoAction()
{
    if (!ActionEnabled()) {
        return;
    }
    switch (mode_) {
    case SaveMode::Load:
        Request(SaveRequest::Confirm, SelectedEntry()->name);
        request_.file = SelectedEntry()->file;
        break;
    case SaveMode::Save: Request(SaveRequest::Confirm, box_); break;
    case SaveMode::Delete: Request(SaveRequest::Delete, SelectedEntry()->file); break;
    }
}

void SaveWindow::ToggleSort()
{
    const sf::Entry *was = SelectedEntry();
    const std::string file = was ? was->file : std::string(); // the file: two extensions can share a name
    order_ = order_ == sf::Order::Newest ? sf::Order::Name : sf::Order::Newest;
    sf::Sort(files_, order_);
    Refilter();
    selected_ = -1;
    for (int i = 0; i < RowCount(); ++i) {
        if (!file.empty() && Row(i).file == file) {
            selected_ = i;
        }
    }
    SetFirst(0);
    if (selected_ >= 0) {
        ScrollTo(selected_);
    }
    Request(SaveRequest::SortChanged);
}

SaveRequest SaveWindow::Take()
{
    SaveRequest r = request_;
    request_ = SaveRequest{};
    return r;
}

void SaveWindow::MouseMove(int x, int y)
{
    mouseX_ = x;
    mouseY_ = y;
    if (dragging_) {
        const int span = kListH - 60 - kThumb, maxFirst = MaxFirst();
        if (span > 0 && maxFirst > 0) {
            const int pos = std::clamp(y - dragOffset_ - kListY - 30, 0, span);
            SetFirst((pos * maxFirst + span / 2) / span);
        }
        return;
    }
    hover_ = At(x, y);
}

void SaveWindow::MouseDown(int x, int y, unsigned nowMs)
{
    ClearMessages();
    const HitAt h = At(x, y);
    pressed_ = h;
    switch (h.hit) {
    case Hit::Row: {
        const bool twice = h.row == lastClickRow_ && nowMs - lastClickMs_ <= kDoubleClickMs;
        lastClickRow_ = h.row;
        lastClickMs_ = nowMs;
        if (twice && mode_ != SaveMode::Delete) { // a double click reads or saves; never deletes
            Select(h.row);
            if (mode_ == SaveMode::Save) {
                Edit();
            }
            DoAction();
            lastClickRow_ = -1;
            break;
        }
        Select(h.row);
        if (mode_ == SaveMode::Save) {
            Edit();
        }
        break;
    }
    case Hit::ArrowUp: SetFirst(first_ - 1); break;
    case Hit::ArrowDown: SetFirst(first_ + 1); break;
    case Hit::Track: SetFirst(first_ + h.above * VisibleRows()); break;
    case Hit::Thumb:
        dragging_ = true;
        dragOffset_ = y - ThumbY();
        break;
    case Hit::Clear:
        box_.clear();
        caret_ = 0;
        Deselect();
        Edit();
        break;
    case Hit::Box:
        caret_ = box_.size();
        Deselect();
        break;
    default: break;
    }
}

void SaveWindow::MouseUp(int x, int y)
{
    dragging_ = false;
    const HitAt h = At(x, y);
    if (h.hit == pressed_.hit) {
        switch (h.hit) {
        case Hit::Sort: ToggleSort(); break;
        case Hit::Action: DoAction(); break;
        case Hit::Export: DoExport(); break;
        case Hit::Cancel: Request(SaveRequest::Close); break;
        default: break;
        }
    }
    pressed_ = HitAt{};
}

void SaveWindow::Wheel(int notches)
{
    SetFirst(first_ - notches * 3);
}

void SaveWindow::RightClick()
{
    Request(SaveRequest::Close);
}

void SaveWindow::Key(int vk, bool ctrl, bool shift)
{
    ClearMessages();
    if (ctrl && !shift) {
        switch (vk) {
        case 'A':
            selFrom_ = 0;
            selTo_ = box_.size();
            caret_ = box_.size();
            return;
        case 'C':
        case kVkInsert: Copy(); return;
        case 'X':
            if (HasSelection()) {
                Copy();
                EraseSelection();
                Edit();
            }
            return;
        case 'V': Paste(); return;
        default: break;
        }
    }
    if (shift && !ctrl) {
        if (vk == kVkInsert) {
            Paste();
            return;
        }
        if (vk == kVkDelete && HasSelection()) {
            Copy();
            EraseSelection();
            Edit();
            return;
        }
    }
    const bool had = HasSelection();
    const size_t from = selFrom_, to = selTo_;
    switch (vk) {
    case kVkEscape: Request(SaveRequest::Close); break;
    case kVkReturn: DoAction(); break;
    case kVkUp:
        Deselect();
        Select(selected_ < 0 ? 0 : std::max(0, selected_ - 1));
        if (mode_ == SaveMode::Save) Edit();
        break;
    case kVkDown:
        Deselect();
        Select(selected_ < 0 ? 0 : std::min(RowCount() - 1, selected_ + 1));
        if (mode_ == SaveMode::Save) Edit();
        break;
    case kVkPrior: SetFirst(first_ - VisibleRows()); break;
    case kVkNext: SetFirst(first_ + VisibleRows()); break;
    // With a selection, the arrows leave it at its start or end (as Windows' text boxes).
    case kVkLeft:
        Deselect();
        caret_ = had ? from : caret_ > 0 ? caret_ - 1 : 0;
        break;
    case kVkRight:
        Deselect();
        caret_ = had ? to : std::min(box_.size(), caret_ + 1);
        break;
    case kVkHome:
        Deselect();
        caret_ = 0;
        break;
    case kVkEnd:
        Deselect();
        caret_ = box_.size();
        break;
    case kVkBack:
        if (EraseSelection()) {
            Edit();
        }
        else if (caret_ > 0) {
            box_.erase(caret_ - 1, 1);
            --caret_;
            Edit();
        }
        break;
    case kVkDelete:
        if (EraseSelection()) {
            Edit();
        }
        else if (caret_ < box_.size()) {
            box_.erase(caret_, 1);
            Edit();
        }
        break;
    default: break;
    }
}

bool SaveWindow::EraseSelection()
{
    if (!HasSelection()) {
        return false;
    }
    const size_t to = std::min(selTo_, box_.size()), from = std::min(selFrom_, to);
    box_.erase(from, to - from);
    caret_ = from;
    Deselect();
    return true;
}

void SaveWindow::Copy()
{
    if (!HasSelection() || !clipboard_.set) {
        return;
    }
    const size_t to = std::min(selTo_, box_.size()), from = std::min(selFrom_, to);
    const std::string part = box_.substr(from, to - from);
    clipboard_.set(sf::Widen(part, acp_));
}

void SaveWindow::Paste()
{
    if (!clipboard_.get) {
        return;
    }
    const std::wstring text = clipboard_.get();
    if (text.empty()) {
        return;
    }
    const bool erased = EraseSelection();
    const std::string typed = sf::Narrow(text, acp_);
    size_t added = 0;
    for (const char ch : typed) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (!sf::Typable(c, extra_, acp_) || static_cast<int>(box_.size()) >= maxLength_ ||
            (c == ' ' && box_.empty())) {
            continue; // as a typed character: not typable, too long, or a space at the start
        }
        box_.insert(caret_, 1, ch);
        ++caret_;
        ++added;
    }
    if (erased || added > 0) {
        Edit();
    }
}

void SaveWindow::Char(unsigned char c)
{
    if (!sf::Typable(c, extra_, acp_)) {
        return; // also Ctrl+A, C, V, X's own characters (0x01, 0x03, 0x16, 0x18)
    }
    const bool erased = EraseSelection();
    if (static_cast<int>(box_.size()) >= maxLength_ || (c == ' ' && box_.empty())) {
        if (erased) {
            Edit();
        }
        return; // too long, or a name that would start with a space
    }
    ClearMessages();
    box_.insert(caret_, 1, static_cast<char>(c));
    ++caret_;
    Edit();
}

void SaveWindow::ClearMessages()
{
    message_.clear();
    exportMessage_.clear();
}

void SaveWindow::Draw(Painter &p, unsigned nowMs)
{
    const bool caretOn = ((nowMs - caretMs_) / kBlinkMs) % 2 == 0;
    p.Panel(kX, kY, kW, kH);
    const bool msg = !message_.empty();
    const Font tf = msg ? messageFont_ : Font::Title;
    const std::string title = fit::Text(p, msg ? message_ : texts_.title[static_cast<int>(mode_)], kW - 32, tf);
    p.Text(title.c_str(), kX + (kW - p.TextWidth(title.c_str(), tf)) / 2, kY + 12, tf);

    // The box: Save's name across the window; Load's and Delete's filter above the list with a clear button.
    const int bx = BoxX(mode_), bw = BoxW(mode_);
    p.Inset(bx, kBoxY, bw, kBoxH);
    const int inner = bw - 24;
    if (box_.empty() && mode_ != SaveMode::Save) {
        p.Text(fit::Text(p, texts_.filter, inner, Font::Label).c_str(), bx + 12, kBoxY + 10, Font::Label);
        if (caretOn) {
            p.Caret(bx + 12, kBoxY + 10, Font::Label); // under the hint's first letter
        }
    }
    else {
        // What is in view: from the start, or so that the caret is at the right end when the text is longer.
        size_t from = 0;
        while (from < caret_ && p.NameTextWidth(box_.substr(from, caret_ - from).c_str(), Font::Label) > inner - 4) {
            ++from;
        }
        std::string view = box_.substr(from);
        while (!view.empty() && p.NameTextWidth(view.c_str(), Font::Label) > inner) {
            view.pop_back();
        }
        if (HasSelection()) { // the selected part of what is in view, highlighted under the letters
            const size_t s0 = std::clamp(selFrom_, from, from + view.size());
            const size_t s1 = std::clamp(selTo_, from, from + view.size());
            if (s1 > s0) {
                const int x0 = p.NameTextWidth(box_.substr(from, s0 - from).c_str(), Font::Label);
                const int x1 = p.NameTextWidth(box_.substr(from, s1 - from).c_str(), Font::Label);
                p.Selection(bx + 11 + x0, kBoxY + 7, x1 - x0 + 2, 18);
            }
        }
        p.NameText(view.c_str(), bx + 12, kBoxY + 10, Font::Label);
        const int cx = bx + 12 + p.NameTextWidth(box_.substr(from, caret_ - from).c_str(), Font::Label) + 1;
        if (caretOn) {
            p.Caret(cx, kBoxY + 10, Font::Label);
        }
    }
    if (mode_ != SaveMode::Save) {
        p.ButtonBar(kClearX, kBoxY + 4, kClearW, hover_.hit == Hit::Clear ? 1 : 0);
        p.Text("X", kClearX + (kClearW - p.TextWidth("X", Font::Normal)) / 2, kBoxY + 10, Font::Normal);
    }

    // The list.
    p.Inset(kListX, kListY, kListW, kListH);
    for (int k = 0; k < VisibleRows() && first_ + k < RowCount(); ++k) {
        const int row = first_ + k, ry = kListY + 8 + k * kRowH;
        const sf::Entry &e = Row(row);
        Font f = Font::Label;
        if (row == selected_) {
            p.Strip(kListX + 6, ry, (kListW - 12) / kTile * kTile);
            f = Font::Value;
        }
        else if (!e.openable) {
            f = Font::Unavailable; // apart from the row under the mouse (Accent), the same colour in some games
        }
        else if (hover_.hit == Hit::Row && hover_.row == row) {
            f = Font::Accent;
        }
        p.NameText(Fit(p, e.file, kListW - 24, f, true).c_str(), kListX + 12, ry + 4, f);
    }
    p.Inset(kScrollX, kListY, kScrollW, kListH);
    auto state = [&](Hit h) {
        return pressed_.hit == h ? ArrowState::Pressed : hover_.hit == h ? ArrowState::Hover : ArrowState::Normal;
    };
    p.ArrowButton(kScrollX + 4, kListY + 4, Arrow::Up, state(Hit::ArrowUp));
    p.ArrowButton(kScrollX + 4, kListY + kListH - 28, Arrow::Down, state(Hit::ArrowDown));
    p.Thumb(kScrollX + 3, ThumbY());

    // The right side, on the panel itself: the file and when it was saved (its preview below: DrawPreview). Save's
    // starts under the name box and takes less room (the box stays clear above it).
    const bool save = mode_ == SaveMode::Save;
    const int ry = save ? kListY - 6 : kBoxY;
    const sf::Entry *e = SelectedEntry();
    auto centred = [&](const std::string &s, int y, Font f, bool name) {
        const std::string fit = name ? Fit(p, s, kRightW - 16, f, true) : fit::Text(p, s, kRightW - 16, f);
        const int w = name ? p.NameTextWidth(fit.c_str(), f) : p.TextWidth(fit.c_str(), f);
        if (name) {
            p.NameText(fit.c_str(), kRightX + (kRightW - w) / 2, y, f);
        }
        else {
            p.Text(fit.c_str(), kRightX + (kRightW - w) / 2, y, f);
        }
    };
    if (e) {
        centred(e->file, ry + 16, Font::Gold, true);
        if (timeText_) {
            centred(core::lang::FormatPattern(texts_.saved, timeText_(e->written)), ry + (save ? 38 : 40), Font::Normal,
                    false);
        }
        if (!e->openable) { // why, in as many lines as it needs (there is no preview below it)
            int y = ry + 64;
            for (const std::string &line :
                 Wrap(p, e->note.empty() ? texts_.notOpenable : e->note, kRightW - 16, Font::Normal)) {
                centred(Fit(p, line, kRightW - 16, Font::Normal, false), y, Font::Normal, false);
                y += kLine;
            }
        }
        else if (!e->note.empty() && exportMessage_.empty()) { // below the preview, above the buttons
            centred(Fit(p, e->note, kRightW - 16, Font::Normal, false), kBottomY - 30, Font::Normal, false);
        }
    }
    else if (mode_ == SaveMode::Save && !box_.empty()) {
        centred(texts_.newFile, ry + 16, Font::Normal, false);
    }
    if (!exportMessage_.empty()) { // below the preview's last line, its own last line just above the buttons
        const Font f = exportFailed_ ? Font::Disabled : Font::Normal;
        std::vector<std::string> lines = Wrap(p, exportMessage_, kRightW - 16, f);
        for (int w = kRightW - 16 - kTile; lines.size() > 1 && w > 0; w -= kTile) { // no last line of one short word
            std::vector<std::string> narrower = Wrap(p, exportMessage_, w, f);
            if (narrower.size() > lines.size()) {
                break;
            }
            lines = std::move(narrower);
        }
        if (lines.size() > static_cast<size_t>(kExportLines)) {
            if (fit::On()) { // the last line goes on, and is cut where it has no more room
                lines[kExportLines - 1] += " " + lines[kExportLines];
            }
            lines.resize(kExportLines);
        }
        int y = kBottomY - 26 - (static_cast<int>(lines.size()) - 1) * kLine;
        for (const std::string &line : lines) {
            centred(line, y, f, false);
            y += kLine;
        }
    }

    // The buttons: the sort button on the left, the action and Cancel on the right.
    auto button = [&](Hit h, int x, int w, const std::string &label, bool enabled) {
        p.ButtonBar(x, kBottomY, w, (hover_.hit == h || pressed_.hit == h) && enabled ? 1 : 0);
        const Font f = enabled ? Font::Normal : Font::Disabled;
        const std::string t = fit::Text(p, label, w - fit::kButtonPad, f);
        p.Text(t.c_str(), x + (w - p.TextWidth(t.c_str(), f)) / 2, kBottomY + 6, f);
    };
    MeasureButtons(p);
    button(Hit::Sort, kSortX, sortW_, order_ == sf::Order::Newest ? texts_.sortNewest : texts_.sortName, true);
    if (ExportShown()) {
        button(Hit::Export, ExportX(), exportW_, texts_.exportAction, export_.enabled);
    }
    button(Hit::Action, ActionX(), actionW_, texts_.action[static_cast<int>(mode_)], ActionEnabled());
    button(Hit::Cancel, CancelX(), cancelW_, texts_.cancel, true);
}

void SaveWindow::DrawTooltip(Painter &p, unsigned nowMs)
{
    if (hover_.hit != Hit::Export || !ExportShown() || export_.enabled || export_.note.empty()) {
        onTip_ = false;
        return;
    }
    if (!onTip_) {
        onTip_ = true;
        tipMs_ = nowMs;
    }
    if (nowMs - tipMs_ >= static_cast<unsigned>(Window::kTipDelayMs)) {
        DrawTip(p, std::string(), export_.note, mouseX_, mouseY_, TipRoom{kX, kY, kX + kW, kY + kH});
    }
}

SaveWindow::PreviewPlaces SaveWindow::Places() const
{
    PreviewPlaces pl;
    pl.room = mode_ == SaveMode::Save ? kListY + kNameTimeSave : kBoxY + kNameTimeLoad;
    pl.roomX = kRightX + (kRightW - kMapRoom) / 2;
    pl.city = pl.room + kMapRoom + kRoomGap;
    pl.table = pl.city + kCityLine + 2 * kLine + kTableGap;
    return pl;
}

void SaveWindow::DrawPreview(Painter &p)
{
    const sf::Entry *e = SelectedEntry();
    if (!e || !e->openable || preview_.state == SavePreview::State::None) {
        return;
    }
    const PreviewPlaces pl = Places();
    auto centred = [&](const std::string &s, int y, Font f) {
        if (s.empty()) {
            return;
        }
        const std::string fit = Fit(p, s, kRightW - 16, f, false);
        p.Text(fit.c_str(), kRightX + (kRightW - p.TextWidth(fit.c_str(), f)) / 2, y, f);
    };
    if (preview_.state == SavePreview::State::Reading) {
        centred(texts_.reading, pl.room, Font::Normal);
        return;
    }
    if (preview_.state == SavePreview::State::NoPreview) {
        centred(texts_.noPreview, pl.room, Font::Normal);
        return;
    }
    const PixelsRef &m = preview_.map;
    if (m.px && m.w > 0 && m.h > 0 && m.w <= kMapRoom && m.h <= kMapRoom) {
        p.Pixels(pl.roomX + (kMapRoom - m.w) / 2, pl.room + (kMapRoom - m.h) / 2, m.w, m.h, m.px, m.w);
    }
    centred(preview_.city, pl.city, Font::Gold);
    centred(preview_.level, pl.city + kCityLine, Font::Normal);
    centred(preview_.date, pl.city + kCityLine + kLine, Font::Normal);

    // The table: the icon, the label and the number, each column flush left, the whole centred.
    struct Row {
        const PixelsRef *icon;
        const std::string *text, *value;
        std::string label; // the text in its room
    } rows[2] = {{&populationIcon_, &texts_.population, &preview_.population, {}},
                 {&fundsIcon_, &texts_.funds, &preview_.funds, {}}};
    int iconW = 0, labelW = 0, valueW = 0;
    for (const Row &r : rows) {
        iconW = std::max(iconW, r.icon->px ? r.icon->w : 0);
        valueW = std::max(valueW, p.TextWidth(r.value->c_str(), Font::Normal));
    }
    const int lead = iconW > 0 ? iconW + kIconGap : 0;
    for (Row &r : rows) {
        r.label = fit::Text(p, *r.text, kRightW - 16 - lead - kValueGap - valueW, Font::Normal);
        labelW = std::max(labelW, p.TextWidth(r.label.c_str(), Font::Normal));
    }
    const int left = kRightX + (kRightW - (lead + labelW + kValueGap + valueW)) / 2;
    int y = pl.table;
    for (const Row &r : rows) {
        if (r.value->empty()) {
            continue;
        }
        if (r.icon->px) { // centred on the letters (about 12 high from the line's top)
            p.Pixels(left + (iconW - r.icon->w) / 2, y + (12 - r.icon->h) / 2, r.icon->w, r.icon->h, r.icon->px,
                     r.icon->w);
        }
        p.Text(r.label.c_str(), left + lead, y, Font::Normal);
        p.Text(r.value->c_str(), left + lead + labelW + kValueGap, y, Font::Normal);
        y += kLine;
    }
}

} // namespace core::options
