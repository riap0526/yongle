// Part of test_guard: an exception, or a longjmp, of the game's own that passes a Guarded call on its way to a handler
// outside it. The "game's" try/catch is an SEH record that takes one code, unwinds with RtlUnwind and jumps out, as VC6's
// __CxxFrameHandler does. What has to hold afterwards: the thread is not taken for one inside a guarded call any more (a
// fault that the game's own handler takes is left to it), the changes of the call are put back, the feature stays on.
//
// The faults outside every Guarded end the program when that does not hold: the test then fails by its exit code.
#pragma once

#include "core/diag/guard.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstring>
#include <initializer_list>

namespace guard_unwind {

using core::diag::Feature;
using core::diag::Guarded;
using core::diag::GuardedLast;
using core::diag::Restore;

constexpr DWORD kThrow = 0xE06D7363, kFault = EXCEPTION_ACCESS_VIOLATION;

inline void *ChainHead()
{
    return const_cast<EXCEPTION_REGISTRATION_RECORD *>(
        reinterpret_cast<volatile NT_TIB *>(NtCurrentTeb())->ExceptionList);
}
inline void SetChainHead(EXCEPTION_REGISTRATION_RECORD *r)
{
    reinterpret_cast<volatile NT_TIB *>(NtCurrentTeb())->ExceptionList = r;
}

struct Rec {
    EXCEPTION_REGISTRATION_RECORD r; // first
    void *jump[5];
    DWORD take; // the code this record takes
};

using RtlUnwind_fn = void(WINAPI *)(void *frame, void *ip, EXCEPTION_RECORD *er, void *value);
inline RtlUnwind_fn g_rtlUnwind = nullptr;

// RtlUnwind up to rec, then out of the Try that made it. er: nullptr for a longjmp (nothing was thrown).
[[noreturn]] inline void LeaveTo(Rec *rec, EXCEPTION_RECORD *er)
{
    static Rec *s_rec;
    static EXCEPTION_RECORD *s_er;
    s_rec = rec;
    s_er = er;
    // It does not keep ebx, esi and edi.
    __asm__ volatile("pushl %%ebx\n\tpushl %%esi\n\tpushl %%edi\n\tpushl $0\n\tpushl %1\n\tpushl $0\n\tpushl %0\n\t"
                     "call *%2\n\tpopl %%edi\n\tpopl %%esi\n\tpopl %%ebx"
                     : : "m"(s_rec), "m"(s_er), "m"(g_rtlUnwind) : "eax", "ecx", "edx", "memory", "cc");
    SetChainHead(s_rec->r.Next);
    __builtin_longjmp(s_rec->jump, 1);
}

inline EXCEPTION_DISPOSITION __cdecl OnException(EXCEPTION_RECORD *er, void *frame, CONTEXT *, void *)
{
    auto *rec = static_cast<Rec *>(frame);
    if ((er->ExceptionFlags & 6) || er->ExceptionCode != rec->take) {
        return ExceptionContinueSearch;
    }
    LeaveTo(rec, er);
}

// The outer handler that takes nothing away: the program goes on where the exception was raised.
inline EXCEPTION_DISPOSITION __cdecl OnGoOn(EXCEPTION_RECORD *er, void *, CONTEXT *, void *)
{
    return er->ExceptionCode == kThrow && !(er->ExceptionFlags & 6) ? ExceptionContinueExecution : ExceptionContinueSearch;
}

inline Rec *g_try = nullptr; // the last Try entered, for JumpOut

// try { fn(arg); return false; } catch (the code) { return true; }
__attribute__((noinline)) inline bool Try(DWORD code, void (*fn)(void *), void *arg)
{
    Rec rec;
    rec.r.Next = static_cast<EXCEPTION_REGISTRATION_RECORD *>(ChainHead());
    rec.r.Handler = reinterpret_cast<PEXCEPTION_ROUTINE>(reinterpret_cast<void *>(&OnException));
    rec.take = code;
    if (__builtin_setjmp(rec.jump)) {
        return true;
    }
    SetChainHead(&rec.r);
    g_try = &rec;
    fn(arg);
    SetChainHead(rec.r.Next);
    return false;
}

inline volatile int *volatile g_nothing = nullptr;

__attribute__((noinline)) inline void Throw(void *)
{
    RaiseException(kThrow, EXCEPTION_NONCONTINUABLE, 0, nullptr);
}
__attribute__((noinline)) inline void JumpOut(void *)
{
    LeaveTo(g_try, nullptr);
}
__attribute__((noinline)) inline void Fault(void *)
{
    *g_nothing = 1;
}
// Ordinary code uses the stack below again.
__attribute__((noinline)) inline void Use(int n)
{
    volatile unsigned char pad[512];
    std::memset(const_cast<unsigned char *>(pad), 0xCC, sizeof(pad));
    if (n) {
        Use(n - 1);
    }
    pad[0] = pad[1];
}
// The game's own handler takes a fault of its own, n frames down.
__attribute__((noinline)) inline bool OwnFaultTaken(int n)
{
    volatile unsigned char pad[512];
    std::memset(const_cast<unsigned char *>(pad), 0xCC, sizeof(pad));
    const bool taken = n ? OwnFaultTaken(n - 1) : Try(kFault, &Fault, nullptr);
    pad[0] = pad[1];
    return taken;
}

inline Feature g_left{"left by an exception"}, g_inner{"left too"}, g_after{"after it"}, g_around{"around it"},
    g_within{"thrown and caught inside"}, g_goesOn{"goes on"}, g_first{"faults first"};

struct Call {
    void (*leave)(void *) = nullptr; // Throw or JumpOut
    volatile int value = 1, other = 1;
    Restore list, inner;
    bool after = false;
};

// A guarded call that changes a value and is left.
inline void Leave(void *p)
{
    auto &c = *static_cast<Call *>(p);
    Guarded(g_left, [](void *q) {
        auto &d = *static_cast<Call *>(q);
        d.list.Set(&d.value, 2);
        d.leave(nullptr);
    }, &c, &c.list);
}

// Two of them, one in the other; both change the same value.
inline void LeaveBoth(void *p)
{
    auto &c = *static_cast<Call *>(p);
    Guarded(g_left, [](void *q) {
        auto &d = *static_cast<Call *>(q);
        d.list.Set(&d.value, 2);
        Guarded(g_inner, [](void *r) {
            auto &e = *static_cast<Call *>(r);
            e.inner.Set(&e.value, 3);
            e.leave(nullptr);
        }, &d, &d.inner);
    }, &c, &c.list);
}

inline DWORD WINAPI OnAnotherThread(void *p)
{
    Call c;
    c.leave = &Throw;
    *static_cast<bool *>(p) = Try(kThrow, &Leave, &c) && c.value == 1 && OwnFaultTaken(0);
    return 0;
}

// check(ok, what); logHas(text): whether the test's log contains it.
inline void Test(void (*check)(bool, const char *), bool (*logHas)(const char *))
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    g_rtlUnwind = reinterpret_cast<RtlUnwind_fn>(
        reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlUnwind")));
    check(g_rtlUnwind != nullptr, "unwinding: RtlUnwind found");
    {
        // With a record of our own first: a head that is only read may be one that an earlier call left behind, at the
        // very address the next call puts its own.
        EXCEPTION_REGISTRATION_RECORD mine;
        mine.Next = static_cast<EXCEPTION_REGISTRATION_RECORD *>(ChainHead());
        mine.Handler = reinterpret_cast<PEXCEPTION_ROUTINE>(reinterpret_cast<void *>(&OnGoOn));
        SetChainHead(&mine);
        const bool done = Guarded(g_within, [](void *) {}, nullptr);
        const void *const after = ChainHead();
        SetChainHead(&mine);
        const bool faulted = !Guarded(g_first, &Fault, nullptr);
        const void *const afterFault = ChainHead();
        SetChainHead(mine.Next);
        check(done && after == &mine, "unwinding: a guarded call that ends leaves the handlers as before");
        check(faulted && afterFault == &mine, "unwinding: ... one that faults too");
    }
    void *const head = ChainHead();

    // Thrown and caught inside a guarded call: nothing of ours.
    check(Guarded(g_within, [](void *) {
        if (!Try(kThrow, &Throw, nullptr)) {
            Fault(nullptr);
        }
    }, nullptr), "unwinding: an exception caught inside a guarded call: the call goes on");
    check(ChainHead() == head, "unwinding: ... and the handlers are as before");
    check(OwnFaultTaken(0), "unwinding: ... and a later fault goes to the game's own handler");

    for (const bool thrown : {true, false}) {
        Call c;
        c.leave = thrown ? &Throw : &JumpOut;
        check(Try(kThrow, &Leave, &c), thrown ? "unwinding: an exception passes a guarded call"
                                              : "unwinding: a longjmp passes a guarded call");
        check(c.value == 1 && c.list.Count() == 0, "unwinding: ... the value it changed is put back");
        check(core::diag::Enabled(g_left), "unwinding: ... its feature stays on");
        check(ChainHead() == head, "unwinding: ... the handlers are as before");
        check(OwnFaultTaken(0), "unwinding: ... a later fault goes to the game's own handler");
        Use(20);
        check(OwnFaultTaken(20), "unwinding: ... also one deeper in the stack");
    }
    check(logHas("diag: feature \"left by an exception\" left in the middle of a call by an exception"),
          "unwinding: the log says which feature it was");
    check(logHas("1 changed value(s) put back; it stays on"), "unwinding: ... and how many values were put back");

    {
        Call c;
        c.leave = &Throw;
        check(Try(kThrow, &LeaveBoth, &c) && c.value == 1 && c.list.Count() == 0 && c.inner.Count() == 0,
              "unwinding: past two guarded calls: the inner one's value first, then the outer one's");
        check(OwnFaultTaken(0), "unwinding: ... a later fault goes to the game's own handler");
    }

    // Caught between two guarded calls: the outer one is still there and guards.
    {
        Call c;
        c.leave = &Throw;
        check(!Guarded(g_around, [](void *p) {
            auto &d = *static_cast<Call *>(p);
            d.inner.Set(&d.other, 5);
            d.after = Try(kThrow, &Leave, &d);
            Fault(nullptr);
        }, &c, &c.inner) && c.after, "unwinding: caught inside an outer guarded call, which then faults: abandoned");
        check(c.value == 1 && c.other == 1 && !core::diag::Enabled(g_around) && core::diag::Enabled(g_left),
              "unwinding: ... only the outer one is off, both values are put back");
        check(ChainHead() == head, "unwinding: ... the handlers are as before");
    }

    // Nobody unwinds: a handler outside lets the call go on. It is still the guarded call it was.
    {
        Call c;
        EXCEPTION_REGISTRATION_RECORD outer;
        outer.Next = static_cast<EXCEPTION_REGISTRATION_RECORD *>(ChainHead());
        outer.Handler = reinterpret_cast<PEXCEPTION_ROUTINE>(reinterpret_cast<void *>(&OnGoOn));
        SetChainHead(&outer);
        const bool done = Guarded(g_goesOn, [](void *p) {
            auto &d = *static_cast<Call *>(p);
            d.list.Set(&d.value, 2);
            RaiseException(kThrow, 0, 0, nullptr);
            d.after = d.value == 2 && d.list.Count() == 1;
            Fault(nullptr);
        }, &c, &c.list);
        SetChainHead(outer.Next);
        check(c.after, "unwinding: a handler outside lets a guarded call go on: nothing is put back");
        check(!done && c.value == 1 && !core::diag::Enabled(g_goesOn), "unwinding: ... and it still guards");
    }

    // After it, guarded calls work as always.
    check(Guarded(g_left, [](void *) {}, nullptr) && ChainHead() == head,
          "unwinding: the same feature runs again, the handlers as before");
    check(!Guarded(g_after, &Fault, nullptr) && !core::diag::Enabled(g_after) && ChainHead() == head,
          "unwinding: a fault in a later guarded call: abandoned, the handlers as before");
    check(OwnFaultTaken(0), "unwinding: ... a later fault goes to the game's own handler");

    // GuardedLast: what is taken inside is left to it; what nobody takes ends the call, after the frames inside let go.
    {
        static Feature last{"asked last"}, thrown{"asked last, thrown"}, around{"around the last"}, within{"within the last"},
            plain{"plain, in the last"};
        static bool taken, wentOn;
        static int letGo;
        check(GuardedLast(last, [](void *) {
            taken = Try(kFault, &Fault, nullptr);
            wentOn = true;
        }, nullptr) && taken && wentOn && core::diag::Enabled(last) && ChainHead() == head,
              "last: a fault that is taken inside: the call goes on, the feature stays on");
        auto inside = [](void *) {
            struct Holds {
                EXCEPTION_REGISTRATION_RECORD r;
            } h;
            h.r.Next = static_cast<EXCEPTION_REGISTRATION_RECORD *>(ChainHead());
            h.r.Handler = reinterpret_cast<PEXCEPTION_ROUTINE>(reinterpret_cast<void *>(
                +[](EXCEPTION_RECORD *er, void *, CONTEXT *, void *) -> EXCEPTION_DISPOSITION {
                    letGo += (er->ExceptionFlags & 6) != 0;
                    return ExceptionContinueSearch;
                }));
            SetChainHead(&h.r);
            Fault(nullptr);
            wentOn = true;
        };
        wentOn = false;
        check(!GuardedLast(last, inside, nullptr) && !wentOn && letGo == 1 && !core::diag::Enabled(last) && ChainHead() == head,
              "last: a fault that nobody takes: abandoned, what is inside let go once, the feature off");
        check(logHas("diag: feature \"asked last\" switched off: exception 0xc0000005"), "last: ... the log says what it was");
        check(!GuardedLast(thrown, &Throw, nullptr) && !core::diag::Enabled(thrown) && ChainHead() == head,
              "last: a C++ exception that nobody takes: abandoned too");
        for (const DWORD code : {0x000006BAu, 0x0EEDFADEu}) { // RPC's and Delphi's
            thrown.off = false;
            static DWORD raise;
            raise = code;
            check(!GuardedLast(thrown, [](void *) { RaiseException(raise, 0, 0, nullptr); }, nullptr) &&
                      !core::diag::Enabled(thrown), "last: a code of a program's own that nobody takes: abandoned too");
        }
        last.off = false;
        wentOn = false;
        check(Guarded(around, [](void *) {
            const bool gone = !GuardedLast(last, &Fault, nullptr);
            wentOn = gone && Guarded(plain, [](void *) {}, nullptr);
        }, nullptr) && wentOn && core::diag::Enabled(around), "last: in a guarded call: that one goes on");
        check(GuardedLast(within, [](void *) { wentOn = !Guarded(plain, &Fault, nullptr); }, nullptr) && wentOn &&
                  !core::diag::Enabled(plain) && core::diag::Enabled(within),
              "last: a guarded call in it takes its own faults first");
        plain.off = false;
        check(!GuardedLast(within, [](void *) { Guarded(plain, &Throw, nullptr); }, nullptr) && core::diag::Enabled(plain) &&
                  !core::diag::Enabled(within) && ChainHead() == head,
              "last: ... and an exception that passes that one ends only the outer");
        check(!logHas("diag: feature \"plain, in the last\" left in the middle"), "last: ... and is not said to be the game's");
        within.off = false;
        for (int i = 0; i < 100; ++i) {
            GuardedLast(within, [](void *) { Try(kFault, &Fault, nullptr); }, nullptr);
        }
        check(core::diag::Enabled(within), "last: a hundred that are taken inside");
        static Feature later{"left later"};
        const bool gameTook = Try(EXCEPTION_ILLEGAL_INSTRUCTION, [](void *) {
            RaiseException(EXCEPTION_ILLEGAL_INSTRUCTION, 0, 0, nullptr);
        }, nullptr);
        check(gameTook && logHas("EXCEPTION 0xc000001d"), "last: ... the log still has room for one of the game's");
        const bool passed = Try(kThrow, [](void *) { Guarded(later, &Throw, nullptr); }, nullptr);
        check(passed && logHas("diag: feature \"left later\" left in the middle"),
              "last: ... and says which feature the game's own exception leaves");
        check(OwnFaultTaken(0), "last: ... a later fault goes to the game's own handler");
    }

    bool other = false;
    if (HANDLE t = CreateThread(nullptr, 0, &OnAnotherThread, &other, 0, nullptr)) {
        WaitForSingleObject(t, 10000);
        CloseHandle(t);
    }
    check(other, "unwinding: the same on another thread");
}

} // namespace guard_unwind
