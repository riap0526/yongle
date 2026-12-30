/* Offline test of what is added to MinHook (third_party/minhook/src/hook.c; not the game): the threads it stops while it
   writes a hook come from a list of this process' own threads, and from the list of the whole computer's, as in MinHook
   itself, whenever the first is not to be had. Both ways: every other thread is stopped and goes on afterwards, and one
   that stands in the bytes that are written is moved to the same instruction of the copy.

   hook.c is included, so that its own functions can be called and the system function it looks up can be another. */
#include <windows.h>
#include <sddl.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef LONG(NTAPI *NextThread)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
static NextThread g_real;  /* the system's */
static NextThread g_given; /* what hook.c finds; NULL: nothing */
static int g_snapshots;    /* lists of the whole computer's threads taken */
static int g_stopped;      /* threads stopped */

static FARPROC Look(HMODULE module, const char *name)
{
    return strcmp(name, "NtGetNextThread") == 0 ? (FARPROC)g_given : GetProcAddress(module, name);
}

static HANDLE Snapshot(DWORD flags, DWORD process)
{
    ++g_snapshots;
    return CreateToolhelp32Snapshot(flags, process);
}

static DWORD WINAPI Stop(HANDLE thread)
{
    const DWORD count = SuspendThread(thread);
    g_stopped += count != 0xFFFFFFFF;
    return count;
}

#ifndef HOOK_C
#define HOOK_C "../../third_party/minhook/src/hook.c"
#endif
#define GetProcAddress Look
#define CreateToolhelp32Snapshot Snapshot
#define SuspendThread Stop
#include HOOK_C
#undef GetProcAddress
#undef CreateToolhelp32Snapshot
#undef SuspendThread

static int g_failures;

static void Check(int ok, const char *way, const char *what)
{
    printf("%-34s %-70s %s\n", way, what, ok ? "ok" : "FAILED");
    g_failures += !ok;
}

/* --- a system function that is not as expected --- */
static int g_calls;

static LONG NTAPI Fails(HANDLE p, HANDLE t, ACCESS_MASK a, ULONG x, ULONG f, PHANDLE next)
{
    return ++g_calls > 3 ? (LONG)0xC0000022 : g_real(p, t, a, x, f, next);
}

static LONG NTAPI EndsAtOnce(HANDLE p, HANDLE t, ACCESS_MASK a, ULONG x, ULONG f, PHANDLE next)
{
    return (LONG)0x8000001A;
}

static LONG NTAPI NeverEnds(HANDLE p, HANDLE t, ACCESS_MASK a, ULONG x, ULONG f, PHANDLE next)
{
    ++g_calls;
    return g_real(p, NULL, a, x, f, next); /* always the first one */
}

static LONG NTAPI OnlyMe(HANDLE p, HANDLE t, ACCESS_MASK a, ULONG x, ULONG f, PHANDLE next)
{
    ++g_calls;
    return DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), next, 0, FALSE,
                           DUPLICATE_SAME_ACCESS)
               ? 0
               : (LONG)0xC0000001;
}

static LONG NTAPI NoThread(HANDLE p, HANDLE t, ACCESS_MASK a, ULONG x, ULONG f, PHANDLE next)
{
    /* this thread, then a handle that is not a thread's (it has no number), then the end */
    if (t == NULL) {
        g_calls = 1;
        return OnlyMe(p, t, a, x, f, next);
    }
    if (++g_calls > 3) {
        return (LONG)0x8000001A;
    }
    *next = CreateEventA(NULL, FALSE, FALSE, NULL);
    return 0;
}

/* --- the other threads --- */
enum { kThreads = 200 }; /* more than the list's first size */
static HANDLE g_threads[kThreads];
static DWORD g_ids[kThreads];
static volatile LONG g_beats[kThreads];
static HANDLE g_end;

/* Whoever asks for a thread made with this gets the rights there were before Windows Vista, and not the newer ones: it
   can be stopped and moved, but not opened for every purpose. */
static SECURITY_ATTRIBUTES g_oldRights = {sizeof(SECURITY_ATTRIBUTES), NULL, FALSE};

static DWORD WINAPI Beat(void *n)
{
    while (WaitForSingleObject(g_end, 1) == WAIT_TIMEOUT) {
        InterlockedIncrement(&g_beats[(INT_PTR)n]);
    }
    return 0;
}

static int Compare(const void *a, const void *b)
{
    const DWORD x = *(const DWORD *)a, y = *(const DWORD *)b;
    return x < y ? -1 : x > y;
}

static DWORD Handles(void)
{
    DWORD n = 0;
    GetProcessHandleCount(GetCurrentProcess(), &n);
    return n;
}

/* One list, as Freeze takes it. */
static void List(const char *way, int snapshots)
{
    FROZEN_THREADS list = {NULL, 0, 0};
    BOOL ok;
    DWORD before;
    int found = 0, me = 0, twice = 0, others = 0;
    UINT i;
    g_pNtGetNextThread = NULL;
    g_snapshots = 0;
    g_calls = 0;
    before = Handles();
    ok = EnumerateThreads(&list);
    Check(ok && list.pItems != NULL, way, "a list");
    Check(g_snapshots == snapshots, way,
          snapshots ? "from the whole computer's threads" : "without the whole computer's threads");
    if (!ok || !list.pItems) {
        return;
    }
    qsort(list.pItems, list.size, sizeof(DWORD), &Compare);
    for (i = 0; i < list.size; ++i) {
        HANDLE t = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, list.pItems[i]);
        me += list.pItems[i] == GetCurrentThreadId();
        twice += i > 0 && list.pItems[i] == list.pItems[i - 1];
        others += t && GetProcessIdOfThread(t) != GetCurrentProcessId();
        if (t) {
            CloseHandle(t);
        }
    }
    for (i = 0; i < kThreads; ++i) {
        found += bsearch(&g_ids[i], list.pItems, list.size, sizeof(DWORD), &Compare) != NULL;
    }
    Check(found == kThreads, way, "every other thread is in it");
    Check(!me, way, "the thread that writes is not");
    Check(!twice, way, "none is in it twice");
    Check(!others, way, "none is another process'");
    HeapFree(g_hHeap, 0, list.pItems);
    for (i = 0; i < 7; ++i) {
        FROZEN_THREADS again = {NULL, 0, 0};
        EnumerateThreads(&again);
        HeapFree(g_hHeap, 0, again.pItems);
    }
    Check(Handles() < before + 6, way, "eight lists leave no handle open");
}

/* --- a hook --- */
static int(__cdecl *g_original)(void);

static int __cdecl Detour(void)
{
    return 100 + g_original();
}

/* nop; nop; nop; nop; nop; mov eax, 7; ret */
static const unsigned char kCode[] = {0x90, 0x90, 0x90, 0x90, 0x90, 0xb8, 7, 0, 0, 0, 0xc3};
/* wait: pause; jmp wait */
static const unsigned char kWait[] = {0xf3, 0x90, 0xeb, 0xfc};

static DWORD PlaceOf(HANDLE thread)
{
    CONTEXT c;
    c.ContextFlags = CONTEXT_CONTROL;
    return GetThreadContext(thread, &c) ? c.Eip : 0;
}

static void PutAt(HANDLE thread, DWORD at)
{
    CONTEXT c;
    c.ContextFlags = CONTEXT_CONTROL;
    GetThreadContext(thread, &c);
    c.Eip = at;
    SetThreadContext(thread, &c);
}

static void Hook(const char *way)
{
    unsigned char *code = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    int(__cdecl *target)(void) = (int(__cdecl *)(void))code;
    HANDLE waiting;
    LONG beats[kThreads];
    MH_STATUS made, on;
    int stopped = 0, still = 0, i;
    memcpy(code, kCode, sizeof(kCode));
    memcpy(code + 0x100, kWait, sizeof(kWait));
    waiting = CreateThread(&g_oldRights, 0, (LPTHREAD_START_ROUTINE)(void *)(code + 0x100), NULL, 0, NULL);
    for (;;) { /* until it is in its own code: moved away from the system's, it would keep the system's locks */
        SuspendThread(waiting);
        if (PlaceOf(waiting) - (DWORD)(code + 0x100) < sizeof(kWait)) {
            break;
        }
        ResumeThread(waiting);
        Sleep(1);
    }
    PutAt(waiting, (DWORD)(code + 3)); /* in the bytes that the hook writes */
    Check(PlaceOf(waiting) == (DWORD)(code + 3), way, "(a thread stands in the bytes to be written)");
    g_pNtGetNextThread = NULL;
    g_original = NULL;
    made = MH_CreateHook((void *)target, (void *)&Detour, (void **)&g_original);
    g_stopped = 0;
    on = made == MH_OK ? MH_EnableHook((void *)target) : made;
    Check(g_stopped > kThreads, way, "every other thread is stopped for it");
    Check(on == MH_OK && code[0] == 0xe9 && target() == 107, way, "the hook is in, and calls the original");
    Check(on == MH_OK && PlaceOf(waiting) == (DWORD)g_original + 3, way, "that thread stands in the copy, at the same place");
    PutAt(waiting, (DWORD)(code + 0x100));
    Check(ResumeThread(waiting) == 1, way, "it is stopped by nobody else");
    for (i = 0; i < kThreads; ++i) {
        const DWORD count = SuspendThread(g_threads[i]);
        stopped += count != 0;
        ResumeThread(g_threads[i]);
        beats[i] = g_beats[i];
    }
    Check(!stopped, way, "no thread is left stopped");
    Sleep(200);
    for (i = 0; i < kThreads; ++i) {
        still += g_beats[i] == beats[i];
    }
    Check(!still, way, "every thread goes on");
    Check(MH_RemoveHook((void *)target) == MH_OK && !memcmp(code, kCode, sizeof(kCode)) && target() == 7, way,
          "the hook is out, the code as it was");
    TerminateThread(waiting, 0);
    WaitForSingleObject(waiting, 1000);
    CloseHandle(waiting);
    VirtualFree(code, 0, MEM_RELEASE);
}

/* The time of one list, in milliseconds (told, not judged). */
static double Time(int times)
{
    LARGE_INTEGER a, b, f;
    int i;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    for (i = 0; i < times; ++i) {
        FROZEN_THREADS list = {NULL, 0, 0};
        EnumerateThreads(&list);
        if (list.pItems) {
            HeapFree(g_hHeap, 0, list.pItems);
        }
    }
    QueryPerformanceCounter(&b);
    return 1000.0 * (double)(b.QuadPart - a.QuadPart) / (double)f.QuadPart / times;
}

int main(void)
{
    static const struct {
        const char *name;
        NextThread given;
        int snapshots;
    } ways[] = {{"its own threads", NULL, 0}, /* (the system's, below) */
                {"no such function", NULL, 1},
                {"it fails on the way", &Fails, 1},
                {"it ends at once", &EndsAtOnce, 1},
                {"it never ends", &NeverEnds, 1},
                {"it names only this thread", &OnlyMe, 1},
                {"it names what is no thread", &NoThread, 1}};
    HANDLE ended;
    double own;
    int i;
    g_real = (NextThread)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread");
    Check(g_real != NULL, "this Windows", "has NtGetNextThread");
    if (!g_real) {
        printf("RESULT: FAIL\n");
        return 1;
    }
    g_end = CreateEventA(NULL, TRUE, FALSE, NULL);
    Check(ConvertStringSecurityDescriptorToSecurityDescriptorA("D:(A;;0x1f03ff;;;WD)", SDDL_REVISION_1,
                                                               &g_oldRights.lpSecurityDescriptor, NULL),
          "(the rights there were", "before Windows Vista)");
    for (i = 0; i < kThreads; ++i) {
        g_threads[i] = CreateThread(i == 7 ? &g_oldRights : NULL, 0x10000, &Beat, (void *)(INT_PTR)i, STACK_SIZE_PARAM_IS_A_RESERVATION, &g_ids[i]);
    }
    /* one that has ended but is still known: it cannot be stopped, and that is no error */
    ended = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)(void *)&GetTickCount, NULL, 0, NULL);
    WaitForSingleObject(ended, 1000);
    MH_Initialize();
    for (i = 0; i < (int)ARRAYSIZE(ways); ++i) {
        g_given = i == 0 ? g_real : ways[i].given;
        List(ways[i].name, ways[i].snapshots);
        if (g_failures) { /* (a hook could stop this very thread) */
            printf("RESULT: FAIL\n");
            return 1;
        }
        Hook(ways[i].name);
    }
    g_given = g_real;
    g_pNtGetNextThread = NULL;
    own = Time(200);
    g_given = NULL;
    g_pNtGetNextThread = NULL;
    printf("one list of %d threads: %.3f ms of its own, %.3f ms of the whole computer's\n", kThreads, own, Time(10));
    SetEvent(g_end);
    for (i = 0; i < kThreads; ++i) {
        WaitForSingleObject(g_threads[i], 1000);
        CloseHandle(g_threads[i]);
    }
    CloseHandle(ended);
    MH_Uninitialize();
    printf("RESULT: %s\n", g_failures ? "FAIL" : "PASS");
    return g_failures ? 1 : 0;
}
