// Offline test of core/hook/layout_table on made-up code: put in, put back, bytes that are not the known ones, bytes
// changed after us, memory that cannot be written, windows that grow, numbers with no room, fields of moved tables (no game, no DLL).
#include "core/hook/layout_table.h"

#include "core/log.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace cs = core::site;
using namespace core::layout;

namespace {

int g_failures = 0;
void Check(bool ok, const char *what)
{
    if (!ok) {
        ++g_failures;
    }
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

constexpr DWORD kBase = 0x400000, kSize = 0x2000;
BYTE *g_memory;
BYTE *Mem(DWORD address) { return g_memory + (address - kBase); }
void Lay(DWORD address, std::vector<BYTE> bytes) { std::memcpy(Mem(address), bytes.data(), bytes.size()); }
int Dw(DWORD address)
{
    int v = 0;
    std::memcpy(&v, Mem(address), 4);
    return v;
}
std::vector<BYTE> Now() { return std::vector<BYTE>(g_memory, g_memory + kSize); }

int g_chosen = 13, g_wide = 0, g_tiles = 0;
int Choose() { return g_chosen; }
int Wide() { return g_wide; }
int Tiles() { return g_tiles; }
int __cdecl Ours() { return 7; }
const BYTE kTable[4] = {};

const Row kOne[] = {
    Byte(0x401000, {0x83, 0xc6, 0x0c}, 14),
    Byte(0x401010, {0x8d, 0x56, 0xf8}, -7),
    Dword(0x401020, {0x68, 0x34, 0x01, 0x00, 0x00}, 0x133),
    Short(0x401030, {0x34, 0x86}, static_cast<short>(0x90c6)),
    Chosen(Byte(0x401040, {0x83, 0xc5, 0x0c}, 0), &Choose),
};
const Row kTwo[] = {
    Jump(0x401100, {0xe8, 0x10, 0x00, 0x00, 0x00}, reinterpret_cast<const void *>(&Ours)),
    Address(0x401110, {0x68, 0x00, 0x18, 0x40, 0x00}, kTable),
};
const Row kGrowing[] = {
    Grows(Dword(0x401200, {0x68, 0x40, 0x01, 0x00, 0x00}, 0x150)),       // a width
    Grows(Byte(0x401210, {0x6a, 0x14}, 0x15), 1, 16),                    // its frame, in tiles
    Grows(Dword(0x401220, {0x68, 0x80, 0x00, 0x00, 0x00}, 0x80), -1, 2), // its left edge
    Byte(0x401230, {0x83, 0xc0, 0x0c}, 13),                              // does not grow
};
const Row kLong[] = {Grows(Byte(0x401300, {0x6a, 0x70}, 0x70))};
const Window kWindows[] = {
    {"one", kOne, 5}, {"two", kTwo, 2}, {"growing", kGrowing, 4, &Tiles}, {"long", kLong, 1, &Wide}};

void Code()
{
    for (const Window &w : kWindows) {
        for (int i = 0; i < w.count; ++i) {
            std::memcpy(Mem(w.rows[i].address), w.rows[i].expect, w.rows[i].size);
        }
    }
}

std::string g_logText;
bool Logged(const char *what)
{
    core_log_close();
    FILE *f = std::fopen("test_layout_table.log", "rb");
    std::string s;
    if (f) {
        char buf[4096];
        for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) {
            s.append(buf, n);
        }
        std::fclose(f);
    }
    core_log_open(GetModuleHandleW(nullptr), "test_layout_table.log");
    return s.find(what) != std::string::npos;
}

constexpr Want kValues{true, false}, kBoth{true, true}, kWider{false, true};

void PutInAndBack()
{
    Code();
    const std::vector<BYTE> game = Now();
    Table t(kWindows, 4);
    Check(t.Wrong() == nullptr, "the rows are apart");
    t.Set({});
    Check(Now() == game && t.RowsChanged() == 0 && !t.Written(0), "nothing asked for: the game's own bytes");
    t.Set(kValues);
    Check(*Mem(0x401002) == 14 && *Mem(0x401012) == 0xf9 && Dw(0x401021) == 0x133 && *Mem(0x401030) == 0xc6 &&
              *Mem(0x401031) == 0x90 && *Mem(0x401042) == 13,
          "one, two and four bytes and a chosen number");
    Check(*Mem(0x401000) == 0x83 && *Mem(0x401020) == 0x68, "the instructions themselves stay");
    const DWORD to = reinterpret_cast<DWORD>(Mem(0x401105)) + static_cast<DWORD>(Dw(0x401101));
    Check(to == reinterpret_cast<DWORD>(&Ours) && Dw(0x401111) == static_cast<int>(reinterpret_cast<DWORD>(kTable)),
          "a call goes to our function, a table is ours");
    Check(t.Written(0) && t.Written(1) && t.Written(2) && t.Written(3) && !t.Written(4), "every window is written");
    Check(t.RowsChanged() == 5 + 2 + 3, "the places that are not the game's own are counted");
    const std::vector<BYTE> ours = Now();
    t.Set(kValues);
    Check(Now() == ours, "asked for again: the same");
    g_chosen = 14;
    t.Set(kValues);
    Check(*Mem(0x401042) == 14, "a chosen number is asked for each time");
    g_chosen = 13;
    t.Set({});
    Check(Now() == game && t.RowsChanged() == 0, "and back: byte for byte the game's");
}

void OneDropped()
{
    Code();
    const std::vector<BYTE> game = Now();
    Table t(kWindows, 4);
    t.Set(kValues);
    std::vector<BYTE> but = Now();
    for (int i = 0; i < kWindows[1].count; ++i) {
        const Row &r = kWindows[1].rows[i];
        std::memcpy(&but[r.address - kBase], r.expect, r.size);
    }
    t.Drop(1);
    Check(Now() == but && t.Written(0) && !t.Written(1) && t.Written(2), "one window dropped: the game's own, the others stay");
    t.Set(kValues);
    Check(Now() == but && !t.Written(1), "and it stays so");
    t.Set({});
    Check(Now() == game, "back");
    Table u(kWindows, 4);
    u.Drop(1);
    u.Set(kValues);
    Check(Now() == but, "dropped before anything was asked for: the same");
    u.Set({});
}

void Wider()
{
    Code();
    const std::vector<BYTE> game = Now();
    Table t(kWindows, 4);
    g_tiles = 32;
    t.Set(kValues);
    Check(Dw(0x401201) == 0x150 && *Mem(0x401211) == 0x15, "a window that could be wider, not asked to be");
    t.Set(kWider);
    Check(Dw(0x401201) == 0x160 && *Mem(0x401211) == 0x16 && Dw(0x401221) == 0x70 && *Mem(0x401232) == 0x0c,
          "wider by 32: from the game's numbers, in pixels, in tiles, half of it to the left");
    Check(*Mem(0x401002) == 0x0c && Dw(0x401111) == 0x401800, "wider only: nothing of the language's");
    t.Set(kBoth);
    Check(Dw(0x401201) == 0x170 && *Mem(0x401211) == 0x17 && Dw(0x401221) == 0x70 && *Mem(0x401232) == 13,
          "both: from the language's numbers");
    g_tiles = 24;
    t.Set(kBoth);
    Check(!t.Written(2) && Dw(0x401201) == 0x140 && *Mem(0x401211) == 0x14 && t.Written(0) && Logged("a part of its unit"),
          "24 is no whole tile: the window stays the game's, the others are written");
    g_tiles = 0;
    g_wide = 15;
    t.Set(kBoth);
    Check(*Mem(0x401301) == 0x7f && t.Written(3), "127 is the most a byte holds");
    g_wide = 16;
    t.Set(kBoth);
    Check(*Mem(0x401301) == 0x70 && !t.Written(3) && Logged("has no room"), "128 has no room in a byte: the game's own");
    g_wide = -240;
    t.Set(kBoth);
    Check(*Mem(0x401301) == 0x80 && t.Written(3), "-128 is the least");
    g_wide = -241;
    t.Set(kBoth);
    Check(!t.Written(3), "-129 has no room");
    g_wide = 0;
    t.Set({});
    Check(Now() == game, "back from all of it");
}

void NotKnown()
{
    // Every byte of every instruction in turn: only its window stays, whole.
    bool only = true, whole = true, back = true;
    int tried = 0;
    for (int w = 0; w < 4; ++w) {
        for (int i = 0; i < kWindows[w].count; ++i) {
            for (int b = 0; b < kWindows[w].rows[i].size; ++b, ++tried) {
                Code();
                *Mem(kWindows[w].rows[i].address + b) ^= 0x40;
                const std::vector<BYTE> game = Now();
                Table t(kWindows, 4);
                t.Set(kValues);
                for (int v = 0; v < 4; ++v) {
                    only = only && t.Written(v) == (v != w);
                }
                for (int k = 0; k < kWindows[w].count; ++k) {
                    const DWORD a = kWindows[w].rows[k].address;
                    whole = whole && std::memcmp(Mem(a), game.data() + (a - kBase), 8) == 0;
                }
                t.Set({});
                back = back && Now() == game;
            }
        }
    }
    std::printf("  %d bytes tried\n", tried);
    Check(only, "a byte that is not the known one: only its window stays");
    Check(whole, "and none of its numbers is written");
    Check(back, "and everything goes back");
    Check(Logged("does not match"), "and it is logged");
}

void ChangedAfterUs()
{
    Code();
    const std::vector<BYTE> game = Now();
    Table t(kWindows, 4);
    t.Set(kValues);
    *Mem(0x401002) = 0x55;
    t.Set({});
    std::vector<BYTE> expect = game;
    expect[0x1002] = 0x55;
    Check(Now() == expect && Logged("not as we left it"), "a place changed after us is left alone, the others go back");
    Code();
    t.Set(kValues);
    Check(!t.Written(0) && t.Written(1) && *Mem(0x401002) == 0x0c, "its window is out from then on");
    t.Set({});
    Check(Now() == game, "back");
}

void MovedField()
{
    // The table the address names was moved: the code holds another number than the known build.
    Code();
    static const cs::MovedField fields[] = {{0x401111, 0}};
    static const DWORD adds[] = {0x1000000};
    const int moved = 0x401800 + 0x1000000;
    std::memcpy(Mem(0x401111), &moved, 4);
    const std::vector<BYTE> game = Now();
    cs::g_movedFields = fields;
    cs::g_fieldAdds = adds;
    cs::g_movedFieldCount = 1;
    Table t(kWindows, 4);
    t.Set(kValues);
    Check(t.Written(1), "a field that moved with its table is known");
    t.Set({});
    Check(Now() == game, "and goes back to its moved number");
    cs::g_movedFieldCount = 0;
}

// A view of a section that is read only: it can be read, and no protection makes it writable.
void *ReadOnly(void *at, const BYTE *bytes, size_t size)
{
    HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 0x10000, nullptr);
    void *all = MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, 0);
    std::memcpy(all, bytes, size);
    UnmapViewOfFile(all);
    void *view = MapViewOfFileEx(section, FILE_MAP_READ, 0, 0, 0, at);
    CloseHandle(section);
    return view;
}

void NotWritable()
{
    Code();
    const std::vector<BYTE> game = Now();
    const BYTE known[] = {0x83, 0xc6, 0x0c}, ours[] = {0x83, 0xc6, 14};
    void *view = ReadOnly(nullptr, known, 3);
    const Row rows[] = {Byte(0x401000, {0x83, 0xc6, 0x0c}, 14),
                        Byte(reinterpret_cast<DWORD>(view) - cs::g_imageShift, {0x83, 0xc6, 0x0c}, 14)};
    const Window w[] = {{"half", rows, 2}, {"two", kTwo, 2}};
    Table t(w, 2);
    t.Set(kValues);
    Check(view && !t.Written(0) && t.Written(1) && t.RowsChanged() == 2 && *Mem(0x401002) == 0x0c && Logged("cannot be written"),
          "a place that cannot be written: what its window has already is put back, the others are written");
    t.Set({});
    Check(Now() == game, "and back");
    UnmapViewOfFile(view);

    void *place = VirtualAlloc(nullptr, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    std::memcpy(place, known, 3);
    const Row later[] = {Byte(reinterpret_cast<DWORD>(place) - cs::g_imageShift, {0x83, 0xc6, 0x0c}, 14)};
    const Window v[] = {{"later", later, 1}};
    Table u(v, 1);
    u.Set(kValues);
    const bool written = u.Written(0) && std::memcmp(place, ours, 3) == 0;
    VirtualFree(place, 0, MEM_RELEASE);
    view = ReadOnly(place, ours, 3);
    u.Set({});
    Check(written && view == place && !u.Written(0) && u.RowsChanged() == 1 && Logged("could not be put back"),
          "a place that cannot be put back is remembered as ours");
    UnmapViewOfFile(view);
    view = VirtualAlloc(place, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    std::memcpy(place, ours, 3);
    u.Set(kValues);
    Check(view == place && std::memcmp(place, known, 3) == 0 && u.RowsChanged() == 0 && !u.Written(0),
          "and put back the next time, then left alone");
    VirtualFree(place, 0, MEM_RELEASE);
}

void WrongRows()
{
    static const Row twice[] = {Byte(0x401000, {0x83, 0xc6, 0x0c}, 1), Byte(0x401002, {0x0c, 0x55}, 1)};
    static const Row next[] = {Byte(0x401000, {0x83, 0xc6, 0x0c}, 1), Byte(0x401003, {0x0c, 0x55}, 1)};
    const Row nothing[] = {Jump(0x401100, {0xe8, 0x10, 0x00, 0x00, 0x00}, nullptr)};
    const Row growing[] = {Grows(Address(0x401110, {0x68, 0x00, 0x18, 0x40, 0x00}, kTable))};
    const Row noUnit[] = {Grows(Byte(0x401000, {0x83, 0xc6, 0x0c}, 1), 1, 0)};
    const Window a[] = {{"a", twice, 1}, {"b", twice + 1, 1}}, b[] = {{"b", next, 2}}, c[] = {{"c", nothing, 1}},
                 d[] = {{"d", growing, 1}}, e[] = {{"e", noUnit, 1}};
    Check(Table(a, 2).Wrong() == &twice[1], "two rows with a byte in common are found, in two windows too");
    Check(Table(b, 1).Wrong() == nullptr, "two rows next to each other are fine");
    Check(Table(c, 1).Wrong() && Table(d, 1).Wrong() && Table(e, 1).Wrong(),
          "a call to nothing, an address that grows, a unit of 0 are found");
}

} // namespace

int main()
{
    DeleteFileW(L"test_layout_table.log");
    core_log_open(GetModuleHandleW(nullptr), "test_layout_table.log");
    g_memory = static_cast<BYTE *>(VirtualAlloc(nullptr, kSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    DWORD old = 0;
    VirtualProtect(g_memory, kSize, PAGE_EXECUTE_READ, &old); // as the game's code is
    cs::g_imageShift = reinterpret_cast<DWORD>(g_memory) - kBase;
    VirtualProtect(g_memory, kSize, PAGE_EXECUTE_READWRITE, &old);
    PutInAndBack();
    OneDropped();
    Wider();
    NotKnown();
    ChangedAfterUs();
    MovedField();
    NotWritable();
    WrongRows();
    core_log_close();
    std::printf("%s (%d failure(s))\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
