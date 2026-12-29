// The walk of an Emperor save's stream: see save_walk.h.
//
// Evidence (Emperor.exe 1.0.1.0, SHA256 6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e): each
// procedure is the store branch of a Serialize read from the disassembly (its address is the procedure's fn), with
// the version word the function stamps; the walk reached item 21 exactly where the end of the stream places it on
// every save at hand. Classes in none of those saves are from the disassembly alone, their store and load branches
// the same.
#include "games/emperor/save_walk.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace emperor::save_walk {
namespace {

enum class Op : uint8_t {
    Ver,       // the version word: a, or b when b is not 0; any when a is kAny. The game writes what its version
               // object holds, and only reading a save sets that to a: until it has read one with such a building,
               // a new city's farms (0x4c05c0) and its palace (0x5095c0) are saved with b, the object's first value
    Skip,      // a bytes
    Call,      // procedure a
    Obj,       // one WriteObject
    FlagObj,   // a flag byte 0 / 1, then one WriteObject when 1
    LenBytes,  // a DWORD length, then that many bytes (the last one 0)
    CountObjs, // a DWORD count, then that many WriteObjects
    Repeat,    // procedure b, a times
    CountCall, // a DWORD count, then procedure a that many times
    FlagCall,  // a flag byte 0 / 1, then procedure a when 1
    Str,       // a string: a DWORD length and the bytes
    FlagStr,   // a flag byte 0 / 1, then a string when 1
    CountStr,  // a DWORD count, then that many strings
};

struct WalkOp {
    Op op;
    uint32_t a;
    uint32_t b;
};
struct WalkProc {
    uint32_t fn;
    uint16_t first, count;
};
struct WalkClass {
    const char *name;
    uint16_t proc;
};
struct WalkItem {
    int item;
    uint32_t proc; // kAny: size bytes written as they are
    uint32_t size;
};

constexpr uint32_t kAny = 0xffffffff;

#include "games/emperor/save_walk_table.inc"

constexpr int kProcCount = sizeof kProcs / sizeof kProcs[0];
constexpr int kClassCount = sizeof kClasses / sizeof kClasses[0];
constexpr size_t kCity = 15366;
constexpr int kCities = 22;
constexpr int kMaxDepth = 64;
constexpr uint32_t kMaxCount = 100000, kMaxStrings = 1000, kMaxString = 256, kMaxBytes = 4096;

class Walker {
public:
    explicit Walker(const std::vector<unsigned char> &d) : d_(d) {}

    bool Run(size_t *pos, std::string *why, int stopAt);
    size_t ItemStart(int item) const { return itemStart_[item]; }
    uint32_t IndexAt(int item) const { return indexAt_[item]; }
    int Reached() const { return reached_; } // the last item started (11: all of 0..10 read)

    struct Entry {
        bool object = false;
        int cls = -1;
        size_t pos = 0; // an object's data
    };
    const std::vector<Entry> &Entries() const { return entries_; }

private:
    bool Fail(const std::string &text)
    {
        if (error_.empty()) {
            error_ = text + " at " + std::to_string(pos_);
        }
        return false;
    }
    bool Need(size_t n) { return d_.size() - pos_ >= n || Fail("past the end"); }
    uint16_t U16() const
    {
        uint16_t v;
        std::memcpy(&v, &d_[pos_], 2);
        return v;
    }
    uint32_t U32() const
    {
        uint32_t v;
        std::memcpy(&v, &d_[pos_], 4);
        return v;
    }
    bool Proc(uint32_t p, int depth);
    bool Object(int depth);
    bool Flag(bool *set);
    bool String();

    const std::vector<unsigned char> &d_;
    size_t pos_ = 0;
    uint32_t index_ = 1; // the archive's object and class numbers start at 1
    std::vector<Entry> entries_ = std::vector<Entry>(1);
    size_t itemStart_[12] = {};
    uint32_t indexAt_[12] = {};
    int reached_ = -1;
    std::string error_;
};

bool Walker::Flag(bool *set)
{
    if (!Need(1)) {
        return false;
    }
    const unsigned char f = d_[pos_];
    if (f > 1) {
        return Fail("a flag byte of " + std::to_string(f));
    }
    ++pos_;
    *set = f == 1;
    return true;
}

bool Walker::String()
{
    if (!Need(4)) {
        return false;
    }
    const uint32_t n = U32();
    if (n > kMaxString) {
        return Fail("a string of " + std::to_string(n) + " bytes");
    }
    pos_ += 4;
    if (!Need(n)) {
        return false;
    }
    pos_ += n;
    return true;
}

bool Walker::Proc(uint32_t p, int depth)
{
    if (p >= static_cast<uint32_t>(kProcCount) || depth > kMaxDepth) {
        return Fail("a procedure out of the table");
    }
    const WalkProc &pr = kProcs[p];
    for (int i = 0; i < pr.count; ++i) {
        const WalkOp &op = kOps[pr.first + i];
        switch (op.op) {
        case Op::Ver:
            if (!Need(2)) {
                return false;
            }
            if (op.a != kAny && U16() != op.a && (op.b == 0 || U16() != op.b)) {
                char fn[16];
                std::snprintf(fn, sizeof fn, "0x%lx", static_cast<unsigned long>(pr.fn));
                return Fail("the version word of " + std::string(fn) + " is " + std::to_string(U16()) + ", not " +
                            std::to_string(op.a));
            }
            pos_ += 2;
            break;
        case Op::Skip:
            if (!Need(op.a)) {
                return false;
            }
            pos_ += op.a;
            break;
        case Op::Call:
            if (!Proc(op.a, depth + 1)) {
                return false;
            }
            break;
        case Op::Obj:
            if (!Object(depth + 1)) {
                return false;
            }
            break;
        case Op::FlagObj: {
            bool set = false;
            if (!Flag(&set) || (set && !Object(depth + 1))) {
                return false;
            }
            break;
        }
        case Op::LenBytes: {
            if (!Need(4)) {
                return false;
            }
            const uint32_t n = U32();
            if (n > kMaxBytes) {
                return Fail("a length of " + std::to_string(n));
            }
            pos_ += 4;
            if (!Need(n) || (n != 0 && d_[pos_ + n - 1] != 0)) {
                return Fail("a string without its end");
            }
            pos_ += n;
            break;
        }
        case Op::CountObjs:
        case Op::CountCall: {
            if (!Need(4)) {
                return false;
            }
            const uint32_t n = U32();
            if (n > kMaxCount) {
                return Fail("a count of " + std::to_string(n));
            }
            pos_ += 4;
            for (uint32_t k = 0; k < n; ++k) {
                if (!(op.op == Op::CountObjs ? Object(depth + 1) : Proc(op.a, depth + 1))) {
                    return false;
                }
            }
            break;
        }
        case Op::Repeat:
            for (uint32_t k = 0; k < op.a; ++k) {
                if (!Proc(op.b, depth + 1)) {
                    return false;
                }
            }
            break;
        case Op::FlagCall: {
            bool set = false;
            if (!Flag(&set) || (set && !Proc(op.a, depth + 1))) {
                return false;
            }
            break;
        }
        case Op::Str:
            if (!String()) {
                return false;
            }
            break;
        case Op::FlagStr: {
            bool set = false;
            if (!Flag(&set) || (set && !String())) {
                return false;
            }
            break;
        }
        case Op::CountStr: {
            if (!Need(4)) {
                return false;
            }
            const uint32_t n = U32();
            if (n > kMaxStrings) {
                return Fail("a string count of " + std::to_string(n));
            }
            pos_ += 4;
            for (uint32_t k = 0; k < n; ++k) {
                if (!String()) {
                    return false;
                }
            }
            break;
        }
        }
    }
    return true;
}

// One WriteObject (MFC 4.2 CArchive::WriteObject): the WORD 0 (null); 0xFFFF, a schema WORD, a name length WORD and
// the name (a class not met before); 0x8000 | its number (a class met before); or an object's number (one written
// before: nothing follows). A new class and a new object each take the next number.
bool Walker::Object(int depth)
{
    if (depth > kMaxDepth) {
        return Fail("objects nested too deep");
    }
    if (!Need(2)) {
        return false;
    }
    const uint16_t tag = U16();
    pos_ += 2;
    if (tag == 0) {
        return true;
    }
    int cls = -1;
    if (tag == 0xffff) {
        if (!Need(4)) {
            return false;
        }
        const uint16_t length = static_cast<uint16_t>(U32() >> 16);
        pos_ += 4;
        if (!Need(length)) {
            return false;
        }
        const char *name = reinterpret_cast<const char *>(&d_[pos_]);
        for (int c = 0; c < kClassCount && cls < 0; ++c) {
            if (std::strlen(kClasses[c].name) == length && std::memcmp(kClasses[c].name, name, length) == 0) {
                cls = c;
            }
        }
        if (cls < 0) {
            return Fail("a class not in the table: " + std::string(name, length));
        }
        pos_ += length;
        Entry e;
        e.cls = cls;
        entries_.push_back(e);
        ++index_;
    }
    else if (tag & 0x8000) {
        const uint32_t k = tag & 0x7fff;
        if (k == 0x7fff || k >= entries_.size() || entries_[k].object || entries_[k].cls < 0) {
            return Fail("a class number that is not a class");
        }
        cls = entries_[k].cls;
    }
    else {
        if (tag == 0x7fff || tag >= entries_.size() || !entries_[tag].object) {
            return Fail("an object number that is not an object");
        }
        return true;
    }
    if (index_ >= 0x7fff) {
        return Fail("more objects than small numbers");
    }
    Entry e;
    e.object = true;
    e.cls = cls;
    e.pos = pos_;
    entries_.push_back(e);
    ++index_;
    return Proc(kClasses[cls].proc, depth + 1);
}

bool Walker::Run(size_t *pos, std::string *why, int stopAt)
{
    pos_ = 2; // the main version word
    for (const WalkItem &item : kItems) {
        itemStart_[item.item] = pos_;
        indexAt_[item.item] = index_;
        reached_ = item.item;
        if (item.item == stopAt) {
            *why = "item " + std::to_string(item.item) + ": stopped here";
            return false;
        }
        const bool ok = item.proc == kAny ? Need(item.size) && ((pos_ += item.size), true) : Proc(item.proc, 0);
        if (!ok) {
            *why = "item " + std::to_string(item.item) + ": " + error_;
            return false;
        }
    }
    itemStart_[11] = pos_;
    indexAt_[11] = index_;
    reached_ = 11;
    *pos = pos_;
    return true;
}

} // namespace

bool WalkStoppingAt(const std::vector<unsigned char> &stream, save_preview::Walked *out, std::string *why, int stopAt)
{
    *out = save_preview::Walked{};
    Walker w(stream);
    size_t end = 0;
    std::string error;
    const bool whole = w.Run(&end, &error, stopAt);
    auto fail = [&](const std::string &text) {
        if (why) {
            *why = text;
        }
        return false;
    };

    // Items 7 and 8 each start with a version word and the list's length.
    auto length = [&](int item) {
        uint32_t n = 0;
        if (w.Reached() > item) {
            std::memcpy(&n, &stream[w.ItemStart(item) + 2], 4);
        }
        return n;
    };
    out->buildingCount = length(7);
    out->figureCount = length(8);

    // Item 7 read whole (the walk went on into item 8): its objects in the order they were written, slot k the k-th
    // (the plain Building class is an empty one). Each building's own slot number must be k, or none is used.
    if (w.Reached() >= 8) {
        const auto &entries = w.Entries();
        bool ok = true;
        for (uint32_t k = w.IndexAt(7); ok && k < w.IndexAt(8) && k < entries.size(); ++k) {
            const Walker::Entry &e = entries[k];
            if (!e.object) {
                continue;
            }
            save_preview::Walked::Slot s;
            s.used = std::strcmp(kClasses[e.cls].name, "Building") != 0;
            if (s.used) {
                int32_t slot = -1;
                if (e.pos + kBuildingSlotAt + 4 > stream.size()) {
                    ok = false;
                    error = "a building past the end";
                    break;
                }
                std::memcpy(&s.type, &stream[e.pos + kBuildingTypeAt], 2);
                std::memcpy(&s.tint, &stream[e.pos + kBuildingTintAt], 2);
                std::memcpy(&slot, &stream[e.pos + kBuildingSlotAt], 4);
                if (slot != static_cast<int32_t>(out->slots.size())) {
                    ok = false;
                    error = "slot " + std::to_string(out->slots.size()) + "'s building says it is " + std::to_string(slot);
                    break;
                }
            }
            out->slots.push_back(s);
        }
        out->slotsRead = ok;
        if (!ok) {
            out->slots.clear();
        }
    }
    if (!whole) {
        return fail(error);
    }

    // Item 10 ends with the 22 city records and 4 bytes; each record starts with its version word 15.
    if (end < 4 + kCity * kCities) {
        return fail("item 10 too short");
    }
    const size_t cities = end - 4 - kCity * kCities;
    for (int i = 0; i < kCities; ++i) {
        uint16_t v;
        std::memcpy(&v, &stream[cities + i * kCity], 2);
        if (v != 15) {
            return fail("city " + std::to_string(i) + "'s version word is not 15");
        }
    }
    out->cities = cities;
    out->citiesRead = true;
    return out->slotsRead || fail(error);
}

bool Walk(const std::vector<unsigned char> &stream, save_preview::Walked *out, std::string *why)
{
    return WalkStoppingAt(stream, out, why, -1);
}

} // namespace emperor::save_walk
