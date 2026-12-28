// Offline test of core/hook/hook (not the game): a hook that goes in, is found and is taken out again; one that is made
// but cannot be enabled (the code is a file mapped so that Windows does not let it be written): not installed, the code
// as it was, and the pointer to the unhooked function as before, not leading to a trampoline that is gone. One that
// cannot be made at all leaves that pointer as it was too.
#include "core/hook/hook.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
    std::printf("%-90s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

using Fn = int(__cdecl *)();
Fn g_original = nullptr;

int __cdecl Detour()
{
    return 100 + (g_original ? g_original() : 0);
}

// mov eax, 7; ret; and room behind it
constexpr unsigned char kCode[32] = {0xb8, 7, 0, 0, 0, 0xc3, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};

// The code from a file, mapped to be read and run but never written (its page cannot be made writable).
void *MapCode(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD put = 0;
    WriteFile(f, kCode, sizeof(kCode), &put, nullptr);
    CloseHandle(f);
    f = CreateFileA(path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                    FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    const HANDLE m = CreateFileMappingA(f, nullptr, PAGE_EXECUTE_READ, 0, 0, nullptr);
    void *view = m ? MapViewOfFile(m, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, 0) : nullptr;
    if (m) {
        CloseHandle(m);
    }
    CloseHandle(f);
    return view;
}

} // namespace

int main()
{
    void *detour = reinterpret_cast<void *>(&Detour);
    void **original = reinterpret_cast<void **>(&g_original);

    void *page = VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    std::memcpy(page, kCode, sizeof(kCode));
    const Fn good = reinterpret_cast<Fn>(page);
    Check(core_hook_install("good", page, detour, original) && good() == 107 && core_hook_is_installed(page),
          "a hook: the calls go to the detour, which reaches the unhooked function");
    Check(core_hook_remove(page) && good() == 7 && !core_hook_is_installed(page), "taken out: the function as before");

    void *view = MapCode("test_hook.bin");
    DWORD was = 0;
    Check(view && !VirtualProtect(view, 5, PAGE_EXECUTE_READWRITE, &was), "code that cannot be made writable");
    if (view) {
        const Fn fixed = reinterpret_cast<Fn>(view);
        g_original = nullptr;
        Check(!core_hook_install("fixed", view, detour, original) && !core_hook_is_installed(view) && fixed() == 7 &&
                  std::memcmp(view, kCode, sizeof(kCode)) == 0,
              "a hook that cannot be enabled: not installed, the function as it was");
        Check(g_original == nullptr, "... and nothing left to call its trampoline by");
        g_original = fixed;
        Check(!core_hook_install("fixed", view, detour, original) && g_original == fixed && g_original() == 7,
              "... again, by a caller that starts with the function itself: it still has that");
        // The same address, now with code that can be written: nothing of the failed hook is in the way.
        UnmapViewOfFile(view);
        void *again = VirtualAlloc(view, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        Check(again == view, "the same address again");
        if (again == view) {
            std::memcpy(again, kCode, sizeof(kCode));
            g_original = nullptr;
            Check(core_hook_install("fixed", view, detour, original) && fixed() == 107 && core_hook_remove(view) && fixed() == 7,
                  "... where the hook goes in once it can be enabled");
        }
    }

    g_original = good;
    Check(!core_hook_install("none", nullptr, detour, original) && g_original == good,
          "a hook that cannot be made: the pointer as it was");

    g_original = nullptr;
    Check(core_hook_install("good again", page, detour, original) && good() == 107, "then another hook: works");
    core_hook_remove_all();
    Check(good() == 7, "all taken out");

    std::printf("%s\n", g_failures ? "FAILED" : "PASS");
    return g_failures ? 1 : 0;
}
