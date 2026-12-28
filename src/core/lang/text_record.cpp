// See text_record.h.
#include "core/lang/text_record.h"

#include "core/hook/hook.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/convert.h"
#include "core/lang/font_text.h"
#include "core/log.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace core::lang::text_record {
namespace {

constexpr int kAbove = 16, kBelow = 48; // the rows looked at around a line of text
constexpr int kCallers = 6, kStackWords = 160;
constexpr size_t kMostFrames = 4000, kMostEntries = 2000;

struct Entry {
    char kind;
    DWORD callers[kCallers];
    int font, x, y, width;
    int left, top, right, bottom;
    std::string text;
};

FILE *g_file = nullptr;
DWORD g_screen = 0;
const Shape *g_shapes = nullptr;
std::vector<Entry> g_frame;
std::set<uint64_t> g_seen;
int g_number = 0;
DWORD g_codeFrom = 0, g_codeTo = 0;

// The text being drawn: one at a time, a text drawn by another's function is part of it.
bool g_inText = false;
Entry g_now;
std::vector<uint16_t> g_before;
int g_from = 0, g_to = 0;

void Callers(const void *stack, DWORD out[kCallers])
{
    std::fill(out, out + kCallers, 0);
    const auto *word = static_cast<const DWORD *>(stack);
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(stack, &info, sizeof info)) {
        return;
    }
    const auto *end = reinterpret_cast<const DWORD *>(static_cast<const char *>(info.BaseAddress) + info.RegionSize);
    int n = 0;
    for (int i = 0; i < kStackWords && word + i < end && n < kCallers; ++i) {
        const DWORD at = word[i];
        if (at >= g_codeFrom + 5 && at < g_codeTo && *reinterpret_cast<const BYTE *>(at - 5) == 0xE8) {
            out[n++] = at - core::site::g_imageShift;
        }
    }
}

uint64_t Hash(const std::vector<Entry> &frame)
{
    uint64_t h = 1469598103934665603u;
    const auto add = [&h](const void *data, size_t size) {
        for (size_t i = 0; i < size; ++i) {
            h = (h ^ static_cast<const unsigned char *>(data)[i]) * 1099511628211u;
        }
    };
    for (const Entry &e : frame) {
        const int numbers[] = {e.kind, static_cast<int>(e.callers[0]), e.font, e.x, e.y, e.left, e.top, e.right, e.bottom};
        add(numbers, sizeof numbers);
        add(e.text.data(), e.text.size());
    }
    return h;
}

extern "C" __attribute__((used)) void __cdecl core_text_record_shape(int index, const int *arguments)
{
    const Shape &s = g_shapes[index];
    if (g_frame.size() >= kMostEntries) {
        return;
    }
    Entry e{};
    e.kind = s.kind;
    Callers(arguments - 1, e.callers);
    e.width = -1;
    e.x = e.left = arguments[s.x];
    e.y = e.top = arguments[s.y];
    e.right = e.left + arguments[s.width] * s.unit;
    e.bottom = e.top + (s.height < 0 ? 1 : arguments[s.height] * s.unit);
    g_frame.push_back(std::move(e));
}

void *g_originals[kMostShapes] = {};

// In front of a function of the game's, whatever its arguments and its convention: everything is as it was when it starts.
template <int N>
__attribute__((naked)) void Before()
{
    __asm__ volatile("pushfl\n\t"
                     "pushal\n\t"
                     "leal 40(%%esp), %%eax\n\t"
                     "pushl %%eax\n\t"
                     "pushl %0\n\t"
                     "calll _core_text_record_shape\n\t"
                     "addl $8, %%esp\n\t"
                     "popal\n\t"
                     "popfl\n\t"
                     "jmpl *%1\n\t"
                     :
                     : "i"(N), "m"(g_originals[N]));
}

void (*const kBefore[kMostShapes])() = {&Before<0>, &Before<1>, &Before<2>, &Before<3>, &Before<4>, &Before<5>};

} // namespace

bool On()
{
    return g_file != nullptr;
}

void Attach(const Shape *shapes, int count, DWORD screen)
{
    constexpr DWORD kChars = 1024;
    wchar_t name[kChars];
    DWORD n = GetEnvironmentVariableW(L"IMPRESSIONS_TEXT_RECORD", name, kChars);
    if (n == 0 || n >= kChars) {
        return;
    }
    while (n > 0 && name[n - 1] == L' ') {
        name[--n] = 0;
    }
    if (n == 0 || !(g_file = _wfopen(name, L"wb"))) {
        core_log("text record: the file could not be made");
        return;
    }
    const auto *image = reinterpret_cast<const BYTE *>(GetModuleHandleW(nullptr));
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(image + reinterpret_cast<const IMAGE_DOS_HEADER *>(image)->e_lfanew);
    g_codeFrom = reinterpret_cast<DWORD>(image) + nt->OptionalHeader.BaseOfCode;
    g_codeTo = g_codeFrom + nt->OptionalHeader.SizeOfCode;
    g_screen = screen;
    g_shapes = shapes;
    int hooked = 0;
    for (int i = 0; i < std::min(count, kMostShapes); ++i) {
        const core::site::Site &s = shapes[i].draw;
        hooked += core::site::Matches(s) && core_hook_install(s.name, reinterpret_cast<void *>(s.address + core::site::g_imageShift),
                                                              reinterpret_cast<void *>(kBefore[i]), &g_originals[i]);
    }
    core_log("text record: on, %d of %d kinds of boxes", hooked, count);
}

void FrameEnd()
{
    if (!g_file || g_frame.empty()) {
        return;
    }
    if (g_seen.size() < kMostFrames && g_seen.insert(Hash(g_frame)).second) {
        ++g_number;
        int place = 0;
        for (const Entry &e : g_frame) {
            std::fprintf(g_file, "%d\t%d\t%02x\t%c\t", g_number, place++, *core::site::At<BYTE>(g_screen), e.kind);
            for (int i = 0; i < kCallers && e.callers[i]; ++i) {
                std::fprintf(g_file, "%s%lx", i ? " " : "", static_cast<unsigned long>(e.callers[i]));
            }
            std::fprintf(g_file, "\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n", e.font, e.x, e.y, e.width, e.left, e.top, e.right,
                         e.bottom, e.text.c_str());
        }
        std::fflush(g_file);
    }
    g_frame.clear();
}

Text::Text(char kind, const char *text, int x, int y, int width, int font, const void *stack) : on_(false)
{
    if (!g_file || g_inText || !text || !*text || g_frame.size() >= kMostEntries) {
        return;
    }
    cjk::Canvas c(nullptr, 0, 0, 0);
    if (!font_text::CanvasNow(&c)) {
        return;
    }
    on_ = g_inText = true;
    g_now = Entry{};
    g_now.kind = kind;
    g_now.font = font;
    g_now.x = x;
    g_now.y = y;
    g_now.width = width;
    Callers(stack, g_now.callers);
    g_now.text = cjk::Classify(text) == cjk::Kind::OneByte ? FromGame(text) : std::string(text);
    for (char &ch : g_now.text) {
        if (static_cast<unsigned char>(ch) < 0x20) {
            ch = ' ';
        }
    }
    g_from = kind == 'M' ? c.top : std::max(c.top, y - kAbove);
    g_to = kind == 'M' ? c.height : std::min(c.height, y + kBelow);
    g_before.clear();
    if (g_from < g_to) {
        g_before.assign(c.pixels + g_from * c.pitch, c.pixels + g_to * c.pitch);
    }
}

Text::~Text()
{
    if (!on_) {
        return;
    }
    g_inText = false;
    cjk::Canvas c(nullptr, 0, 0, 0);
    if (font_text::CanvasNow(&c) && g_from < g_to && g_before.size() == static_cast<size_t>(g_to - g_from) * c.pitch) {
        int left = c.pitch, right = 0, top = g_to, bottom = 0;
        for (int y = g_from; y < g_to; ++y) {
            const uint16_t *was = g_before.data() + static_cast<size_t>(y - g_from) * c.pitch, *is = c.pixels + y * c.pitch;
            if (std::equal(is, is + c.pitch, was)) {
                continue;
            }
            const int first = static_cast<int>(std::mismatch(is, is + c.pitch, was).first - is);
            int last = c.pitch;
            while (is[last - 1] == was[last - 1]) {
                --last;
            }
            left = std::min(left, first);
            right = std::max(right, last);
            top = std::min(top, y);
            bottom = y + 1;
        }
        if (right > left) {
            g_now.left = left;
            g_now.top = top;
            g_now.right = right;
            g_now.bottom = bottom;
        }
    }
    g_frame.push_back(std::move(g_now));
}

} // namespace core::lang::text_record
