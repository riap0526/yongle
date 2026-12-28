#include "games/emperor/message_box.h"

#include "core/diag/guard.h"
#include "core/lang/text_lines.h"
#include "core/log.h"
#include "core/ui/message_rows.h"

#include <cstring>

// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328b...53c0e):
// - The message list sidebar_list 0xa59758: +0 x, +4 y, +8 width, +0xc height, +0x10 the messages it can show, +0x14
//   how many are shown at a time, +0x18 the first one shown (the scroll), +0x1c the mouse on it. sidebar_list_layout
//   0x449260 (ecx = the list, no stack arguments, ret) sets x = sidebar_x + 0x10, y 0x1ce, width 0xb4, height 0x68
//   at a screen width of 800 and 0x10e otherwise, counts the messages it can show and sets +0x14 to 1 and +0x18 to
//   0 on both of its exits (0x4492e2, 0x4492f1). +0x14 is read only by sidebar_list_draw (0x4490c9) and written
//   only by sidebar_list_layout (every reference to 0xa59758..0xa59774 in the exe).
// - sidebar_list_draw 0x448f40 (ecx = the list, no stack arguments, ret; called by sidebar_panel_draw 0x53ade5 while
//   the box shows the messages, sidebar_box_mode 0x115f58c != 1) sets the wrapped height 0x10c73d4 to 0 and, from
//   the first one shown on, for each message that message_display_mode 0x546da0 (thiscall on 0x10de0c8, the
//   message, ret 4) does not answer 0 and whose number gives a text (message_text_id 0x4a5960, __cdecl, >= 0),
//   fetches its text, writes its date in front and at 0x4490c0 calls text_draw_wrapped 0x528d40 (__cdecl: text,
//   x + 5, y + 5 + the wrapped height, width, font, 0; the caller pops them) until +0x14 have been drawn (0x4490d6).
//   It has no bottom: more than one message at a time would pass the box. Its arrows (image_buttons_draw, tables
//   0x81b698 at 800 and 0x81b6d0) are at x + width + 10, y + 31 and y + 260 (y + 92 at 800).
// - text_draw_wrapped and its word function 0x528e50 are Zeus's 0x5090a0 and 0x5091b0 instruction for instruction
//   (core/ui/message_rows): each line takes 5 + text_line_height 0x10c72c8 rows, added to 0x10c73d4. The character
//   width: text_char_width 0x527b90 (__cdecl character, font; ret).
// - sidebar_list_input 0x449160 (ecx = the list, no stack arguments, ret): +0x1c = 0; with more than one message,
//   buttons_handle 0x44a170 (__cdecl x + width, y, the arrows' table, 2; eax: a button acted) and nothing else when
//   it acted; the mouse (0x10de0a0, 0x10de09c) within x..x + width and y..y + height (both ends in): +0x1c = 1, and
//   on a press (mouse_left_pressed 0x10de06f) it counts the messages as the drawing picks them and opens the one
//   after the first shown, wherever the box was clicked: message_open 0x5476b0 (__cdecl, its index in the list;
//   ret). The city screen's input calls it at 0x5398d5 whatever the box shows (after the minimap's input when the box
//   shows the minimap); 0x538110 calls it only while the box shows the messages.
// - The messages: count 0x1192b30, 0x40 bytes each, the message's number (a short) at 0x1192b88 + 0x40 x i (the
//   address message_display_mode is given).
// - The box's backdrop is the side panel's picture, drawn only when the whole screen is drawn again: screen_redraw
//   0x10de036 is read by screen_draw_background 0x5371f0 (game_frame, every frame), which draws the background and
//   clears it. The text is drawn over it on every frame, so a list that changes needs that redraw.
namespace emperor::message_box {
namespace {

namespace mr = core::ui::message_rows;
using core::site::At;

using List_fn = void(__fastcall *)(void *list, void *);
using Wrapped_fn = void(__cdecl *)(const char *text, int x, int y, int w, int font, int flags);
using CharWidth_fn = int(__cdecl *)(int c, int font);
using Handle_fn = int(__cdecl *)(int x, int y, void *table, int count);
using DisplayMode_fn = int(__fastcall *)(void *self, void *, void *message); // __thiscall, 1 argument, ret 4
using TextId_fn = int(__cdecl *)(int number);
using Open_fn = void(__cdecl *)(int index);

// Hooked.
const Site kListDraw{"sidebar_list_draw", 0x448f40, {0xa1, 0x30, 0x2b, 0x19, 0x01, 0x81, 0xec, 0x28}};
const Site kListInput{"sidebar_list_input", 0x449160, {0x53, 0x55, 0x56, 0x8b, 0xf1, 0xbb, 0x01, 0x00}};
// The call that draws a message (call text_draw_wrapped; mov eax, [esp + ...]): ours while active.
const Site kTextCall{"sidebar_list_draw text call", 0x4490c0, {0xe8, 0x7b, 0xfc, 0x0d, 0x00, 0x8b, 0x44, 0x24}};
// Called.
const Site kWrapped{"text_draw_wrapped", 0x528d40, {0x51, 0x53, 0x8b, 0x5c, 0x24, 0x14, 0x55, 0x8b}};
const Site kCharWidth{"text_char_width", 0x527b90, {0x8b, 0x44, 0x24, 0x04, 0x84, 0xc0, 0x75, 0x03}};
const Site kHandle{"buttons_handle", 0x44a170, {0x53, 0x55, 0x8b, 0x6c, 0x24, 0x18, 0x33, 0xdb}};
const Site kDisplayMode{"message_display_mode", 0x546da0, {0x53, 0x55, 0x56, 0x57, 0x8b, 0x7c, 0x24, 0x14}};
const Site kTextId{"message_text_id", 0x4a5960, {0x8b, 0x44, 0x24, 0x04, 0x3d, 0xe6, 0x07, 0x00}};
const Site kOpen{"message_open", 0x5476b0, {0x8b, 0x44, 0x24, 0x04, 0x8b, 0x0d, 0x30, 0x2b}};

const Site *const kSites[] = {&kListDraw, &kListInput, &kTextCall, &kWrapped, &kCharWidth,
                              &kHandle,   &kDisplayMode, &kTextId, &kOpen};

constexpr int kX = 0, kY = 4, kW = 8, kH = 0xc, kCanShow = 0x10, kShown = 0x14, kFirst = 0x18, kHovered = 0x1c;
constexpr DWORD kMessageNumbers = 0x1192b88;
constexpr int kMessageSize = 0x40;
constexpr DWORD kMessageOptions = 0x10de0c8;
constexpr DWORD kArrows800 = 0x81b698, kArrows = 0x81b6d0;
constexpr int kNarrowWidth = 800;

const Var<int> kMessageCount{0x1192b30};
const Var<int> kBoxMode{0x115f58c}; // 1: the minimap
const Var<int> kWrapHeight{0x10c73d4};
const Var<int> kLineHeight{0x10c72c8};
const Var<unsigned char> kRedraw{0x10de036};
const Var<char> kPressed{0x10de06f};
const Var<int> kMouseX{0x10de0a0}, kMouseY{0x10de09c};
const Var<int> kScreenWidth{0x10de01c};

List_fn o_ListDraw = nullptr;
List_fn o_ListInput = nullptr;

core::diag::Feature g_feature{"message box (games/emperor/message_box)"};
bool g_installed = false; // the hooks are in (or, offline, the detours are called directly)
bool g_patched = false;   // the game's call is ours
bool g_fellBack = false;
bool g_loggedMeasure = false;

// One drawing of the box (sidebar_list_draw with our call inside it).
struct Drawing {
    bool on = false; // between the detour's start and end: +0x14 is ours
    int saved = 1;   // the game's +0x14
    BYTE *list = nullptr;
    int bottom = 0;  // the last row a message may take
    bool stopped = false;
    int drawn = 0;
    unsigned hash = 0;
} g_draw;

mr::MessageList g_rows; // ids: the order drawn (0 = the first one shown)
int g_rowsFirst = -1;   // the list's first shown when g_rows was drawn
unsigned g_lastHash = 0;
bool g_hasLast = false;

int &Field(BYTE *list, int offset)
{
    return *reinterpret_cast<int *>(list + offset);
}

bool Active()
{
    return g_installed && g_patched && core::diag::Enabled(g_feature);
}

unsigned Mix(unsigned h, unsigned v)
{
    return (h ^ v) * 16777619u;
}

// The 5 bytes at the game's call: ours (call TextCall) or the game's own.
void __cdecl TextCall(const char *text, int x, int y, int w, int font, int flags);
bool PutCall(bool ours)
{
    BYTE code[5];
    std::memcpy(code, kTextCall.expect, sizeof(code));
    if (ours) {
        const DWORD next = kTextCall.address + g_imageShift + 5;
        const DWORD rel = reinterpret_cast<DWORD>(&TextCall) - next;
        std::memcpy(code + 1, &rel, 4);
    }
    return PatchCode(kTextCall.address + g_imageShift, code, sizeof(code));
}

void FallBack(const char *why)
{
    core::diag::Disable(g_feature, why);
    if (g_draw.on) {
        Field(g_draw.list, kShown) = g_draw.saved; // the game's loop reads it on every message: it stops now
        g_draw.on = false;
    }
    if (g_patched) {
        if (!PutCall(false)) {
            core_log("message box: the game's call could not be put back");
        }
        g_patched = false;
    }
    g_rows.Begin();
    g_rowsFirst = -1;
    *kRedraw = 1;
    if (!g_fellBack) {
        g_fellBack = true;
        core_log("message box: off after an error (%s); the game's own box (one message at a time) from now on", why);
    }
}

// ---- drawing ----

void BeginDraw(void *p)
{
    BYTE *list = static_cast<BYTE *>(p);
    g_draw.list = list;
    g_draw.saved = Field(list, kShown);
    g_draw.bottom = Field(list, kY) + Field(list, kH) - kBottomMargin;
    g_draw.stopped = false;
    g_draw.drawn = 0;
    g_draw.hash = Mix(2166136261u, static_cast<unsigned>(Field(list, kFirst)));
    g_rows.Begin();
    g_rowsFirst = Field(list, kFirst);
    const int count = *kMessageCount;
    Field(list, kShown) = count > 1 ? count : 1; // the game's loop goes on to the last message (we stop drawing)
    g_draw.on = true;
}

void EndDraw(void *)
{
    const unsigned h = Mix(g_draw.hash, static_cast<unsigned>(g_draw.drawn));
    if (g_hasLast && h != g_lastHash) {
        *kRedraw = 1; // the side panel's picture again under the text on the next frame (no old text left)
    }
    g_lastHash = h;
    g_hasLast = true;
}

void __fastcall ListDraw_detour(void *list, void *)
{
    if (!Active()) {
        Original(o_ListDraw, kListDraw)(list, nullptr);
        return;
    }
    if (!core::diag::Guarded(g_feature, &BeginDraw, list)) {
        FallBack("the message box's drawing could not start");
        Original(o_ListDraw, kListDraw)(list, nullptr);
        return;
    }
    Original(o_ListDraw, kListDraw)(list, nullptr);
    if (g_draw.on) {
        Field(static_cast<BYTE *>(list), kShown) = g_draw.saved;
        g_draw.on = false;
        if (!core::diag::Guarded(g_feature, &EndDraw, nullptr)) {
            FallBack("the message box's drawing");
        }
    }
}

// No more messages in this drawing: the game's count back, so its loop (which reads it after every message) ends
// now instead of fetching and writing every message left in the list.
void Stop()
{
    g_draw.stopped = true;
    Field(g_draw.list, kShown) = g_draw.saved;
}

int CharWidth(unsigned char c, void *font)
{
    return Function<CharWidth_fn>(kCharWidth)(c, *static_cast<int *>(font));
}

struct Call {
    const char *text;
    int y, w, font;
    bool draw;
    int lines, rows;
    int pitch, lineHeight; // from one line to the next, and the game's line height when that was asked for
};

// Whether this message is drawn: not after one that did not fit; the first one always (as the game draws it).
void Decide(void *p)
{
    Call &c = *static_cast<Call *>(p);
    c.draw = false;
    if (g_draw.stopped) {
        return;
    }
    int font = c.font;
    c.lineHeight = *kLineHeight;
    c.pitch = 5 + c.lineHeight;
    c.lines = core::lang::text_lines::Count(c.text, c.w, c.font, c.lineHeight, &c.pitch); // the language's font
    if (c.lines == 0) {
        c.lines = mr::WrapLines(reinterpret_cast<const unsigned char *>(c.text), c.w, &CharWidth, &font);
    }
    if (g_draw.drawn > 0 && !mr::Fits(c.y, c.lines, c.pitch - 5, g_draw.bottom)) {
        Stop();
        return;
    }
    c.draw = true;
}

void Drawn(void *p)
{
    Call &c = *static_cast<Call *>(p);
    const int lineHeight = *kLineHeight;
    if (!g_loggedMeasure && c.rows != c.lines * (c.pitch + lineHeight - c.lineHeight)) {
        g_loggedMeasure = true;
        core_log("message box: a message measured %d lines but drew %d rows (line height %d)", c.lines, c.rows,
                 lineHeight);
    }
    g_rows.Add(g_draw.drawn, c.y, c.y + c.rows);
    unsigned h = Mix(g_draw.hash, static_cast<unsigned>(c.y));
    for (const char *t = c.text; *t; ++t) {
        h = Mix(h, static_cast<unsigned char>(*t));
    }
    g_draw.hash = h;
    ++g_draw.drawn;
    *kWrapHeight += kGap;
    if (c.y + c.rows + kGap >= g_draw.bottom) {
        Stop();
    }
}

// In place of the game's call of text_draw_wrapped in sidebar_list_draw (the same arguments; the caller pops them).
void __cdecl TextCall(const char *text, int x, int y, int w, int font, int flags)
{
    const Wrapped_fn draw = Function<Wrapped_fn>(kWrapped);
    if (!g_draw.on || !core::diag::Enabled(g_feature)) {
        draw(text, x, y, w, font, flags);
        return;
    }
    Call c{text, y, w, font, false, 0, 0, 0, 0};
    if (!core::diag::Guarded(g_feature, &Decide, &c)) {
        FallBack("measuring a message");
        draw(text, x, y, w, font, flags); // as the game draws it (and its loop stops after it)
        return;
    }
    if (!c.draw) {
        return;
    }
    const int before = *kWrapHeight;
    draw(text, x, y, w, font, flags);
    c.rows = *kWrapHeight - before;
    if (!core::diag::Guarded(g_feature, &Drawn, &c)) {
        FallBack("a message drawn");
    }
}

// ---- input ----

// The index in the game's list of the n-th message as the drawing picks them (n from 1), -1 for none: the counting
// of sidebar_list_input 0x449203..0x44924b.
int IndexOf(int n)
{
    const int count = *kMessageCount;
    int seen = 0;
    for (int i = 0; i < count; ++i) {
        void *m = At<void>(kMessageNumbers + static_cast<DWORD>(i * kMessageSize));
        if (Function<DisplayMode_fn>(kDisplayMode)(At<void>(kMessageOptions), nullptr, m) == 0) {
            continue;
        }
        const int number = *static_cast<const short *>(m);
        if (number < 0 || Function<TextId_fn>(kTextId)(number) < 0) {
            continue;
        }
        if (++seen == n) {
            return i;
        }
    }
    return -1;
}

// sidebar_list_input as the game has it, but a press opens the message under the mouse (none between two or
// below the last).
void Input(void *p)
{
    BYTE *list = static_cast<BYTE *>(p);
    list[kHovered] = 0;
    const int x = Field(list, kX), y = Field(list, kY), w = Field(list, kW), h = Field(list, kH);
    if (Field(list, kCanShow) > 1) {
        void *table = At<void>(*kScreenWidth == kNarrowWidth ? kArrows800 : kArrows);
        if (Function<Handle_fn>(kHandle)(x + w, y, table, 2) != 0) {
            return;
        }
    }
    const int mx = *kMouseX, my = *kMouseY;
    if (mx < x || mx > x + w || my < y || my > y + h) {
        return;
    }
    list[kHovered] = 1;
    if (*kPressed == 0) {
        return;
    }
    const int k = g_rows.At(my);
    if (k < 0 || g_rowsFirst != Field(list, kFirst)) {
        return;
    }
    const int index = IndexOf(Field(list, kFirst) + k + 1);
    if (index >= 0) {
        Function<Open_fn>(kOpen)(index);
    }
}

void __fastcall ListInput_detour(void *list, void *)
{
    if (Active()) {
        if (*kBoxMode != 1) {
            if (core::diag::Guarded(g_feature, &Input, list)) {
                return;
            }
            FallBack("the message box's input");
        }
        else {
            // The box shows the minimap: the rows drawn before are not on screen any more (a city loaded or started
            // also brings the box back to the minimap). The messages' next drawing lays them out again.
            g_rows.Begin();
            g_rowsFirst = -1;
        }
    }
    Original(o_ListInput, kListInput)(list, nullptr);
}

const Detour kDetours[] = {
    {&kListDraw, reinterpret_cast<void *>(&ListDraw_detour)},
    {&kListInput, reinterpret_cast<void *>(&ListInput_detour)},
};

// Every site as the known build has it (in the game or in the offline test's copy of it).
bool SitesMatch()
{
    for (const Site *s : kSites) {
        const void *at = At<const void>(s->address);
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(at, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
            std::memcmp(at, s->expect, sizeof(s->expect)) != 0) {
            core_log("message box: %s at 0x%lx does not match; the game's own box (one message at a time)", s->name,
                     static_cast<unsigned long>(s->address));
            return false;
        }
    }
    return true;
}

bool Redirect()
{
    if (!PutCall(true)) {
        core::diag::Disable(g_feature, "the game's call could not be changed");
        core_log("message box: the game's call could not be changed; the game's own box (one message at a time)");
        return false;
    }
    g_patched = true;
    return true;
}

} // namespace

bool Attach()
{
    if (!SitesMatch()) {
        return false;
    }
    if (!Install(kListDraw, &ListDraw_detour, o_ListDraw) || !Install(kListInput, &ListInput_detour, o_ListInput)) {
        // A hook already in calls the game's own while the call is not ours.
        core::diag::Disable(g_feature, "a hook could not be installed");
        core_log("message box: a hook could not be installed; the game's own box (one message at a time)");
        return false;
    }
    g_installed = true;
    if (!Redirect()) {
        return false;
    }
    core_log("message box: as many messages as fit, %d px apart; a click opens the message under it", kGap);
    return true;
}

const Detour *Detours(int *count)
{
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

bool AttachForTest()
{
    if (!SitesMatch()) {
        return false;
    }
    g_installed = true;
    return Redirect();
}

bool ActiveForTest()
{
    return Active();
}

} // namespace emperor::message_box
