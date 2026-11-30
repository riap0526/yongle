// [gameplay] message_list_full in Emperor (message_list.h). The rule, the setting and the log are the core's; here
// are Emperor's addresses.
//
// message_slot_take 0x547500 (Emperor.exe SHA-256 6373328b...3c0e): no arguments, ret, the record in eax (or -1 when
// the list is full: cmp ecx, 0x3e8 at 0x547526); its only caller is city_message_post (0x546ed2), which drops the
// message on -1 (0x546edc) and otherwise adds 1 to message_count and to the sequence counter (0x546f57). Records:
// 1,000 of 0x40 bytes from 0x1192b78 (+8 year, +0xa kind, +0xc sequence, +0xf month: the writes at
// 0x546f1c..0x546f4d). The popup queue: 20 ints of sequence numbers at 0x11929d0 (0x547105..0x54712c). The template's
// category: a short at 0x10c761a + kind * 0x50; the game's own "delete read messages" (0x547790) keeps category 4,
// the tutorial's messages.
#include "games/emperor/message_list.h"

#include "core/diag/guard.h"
#include "core/sim/message_list.h"

namespace emperor::message_list {
namespace {

namespace ml = core::sim::message_list;

const Site kSlotTake{"message_slot_take", 0x547500, {0x66, 0x83, 0x3d, 0x82, 0x2b, 0x19, 0x01, 0x00}};

core::diag::Feature g_feature{"full message list (games/emperor/message_list)"};

const ml::Layout kLayout{"emperor",
                         &g_feature,
                         0x1192b78, // the first record
                         1000,
                         0x40,
                         0xa,       // kind
                         0xc,       // sequence
                         0x8,       // year
                         0xf,       // month
                         0x1192b30, // message_count
                         0x1192b24, // message_current
                         0x1192b34, // the sequence counter
                         0xd623fc,  // year (read at 0x546efb)
                         0xc82eec,  // month (read at 0x546f0e)
                         0x11929d0, // the popup queue
                         20,
                         0x10c761a, // the templates' categories
                         0x50,
                         4};

int(__cdecl *o_SlotTake)() = nullptr;

int __cdecl SlotTake_detour()
{
    return ml::Take(kLayout, Original(o_SlotTake, kSlotTake));
}

} // namespace

void RegisterSettings()
{
    ml::RegisterSettings();
}

void Attach()
{
    if (!Matches(kSlotTake)) {
        core::diag::Disable(g_feature, "message_slot_take does not match");
        ml::Attach(kLayout, false, "message_slot_take does not match the known Emperor.exe");
        return;
    }
    if (!Install(kSlotTake, &SlotTake_detour, o_SlotTake)) {
        core::diag::Disable(g_feature, "the hook could not be installed");
        ml::Attach(kLayout, false, "the hook on message_slot_take could not be installed");
        return;
    }
    ml::Attach(kLayout, true, nullptr);
}

void LogState()
{
    ml::LogState(kLayout);
}

const Detour *Detours(int *count)
{
    static const Detour kDetours[] = {
        {&kSlotTake, reinterpret_cast<void *>(&SlotTake_detour)},
    };
    *count = static_cast<int>(sizeof(kDetours) / sizeof(kDetours[0]));
    return kDetours;
}

} // namespace emperor::message_list
