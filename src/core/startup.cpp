#include "core/startup.h"

#include "core/config.h"
#include "core/diag/background.h"
#include "core/diag/environment.h"
#include "core/game.h"
#include "core/diag/stall.h"
#include "core/diag/guard.h"
#include "core/display/virtual_display.h"
#include "core/hook/hook.h"
#include "core/log.h"
#include "core/output/sdl_output.h"
#include "core/platform/dpi.h"
#include "core/platform/timing.h"
#include "core/settings/settings.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstring>

// ---------------------------------------------------------------------------------------------
// Exe entry point hook. The entry point (WinMainCRTStartup for VC6) takes no arguments and never returns, so
// the detour is a naked stub: save all registers, run the start-up work, restore them and jump to the
// trampoline, leaving the stack exactly as the loader set it up.

namespace {

// Settings the core itself applies when they change in our panel (core/settings/settings.h).
bool ApplyTimer(int, const char *v, bool initial)
{
    if (!initial) {
        if (std::strcmp(v, "on") == 0) {
            core_timer_begin();
        }
        else {
            core_timer_end();
        }
    }
    return true;
}

bool ApplyPresent(int, const char *v, bool initial)
{
    if (initial) {
        return true;
    }
    // display <-> cap60: only the output thread's vsync interval changes. original presents on the game thread
    // without an output thread: switching to or from it needs a restart.
    core_present_mode m = std::strcmp(v, "cap60") == 0     ? CORE_PRESENT_CAP60
                          : std::strcmp(v, "display") == 0 ? CORE_PRESENT_DISPLAY
                                                           : CORE_PRESENT_ORIGINAL;
    return core::output::SetPresentMode(m);
}

bool ApplyScaling(int, const char *v, bool initial)
{
    if (initial) {
        return true;
    }
    core::output::SetScaling(std::strcmp(v, "nearest") == 0  ? CORE_SCALING_NEAREST
                             : std::strcmp(v, "linear") == 0 ? CORE_SCALING_LINEAR
                                                             : CORE_SCALING_SHARP_BILINEAR);
    return true;
}

void AttachCoreSettings()
{
    core::settings::OnChange(core::settings::Find("timing", "high_resolution_timer"), &ApplyTimer);
    core::settings::OnChange(core::settings::Find("video", "present"), &ApplyPresent);
    core::settings::OnChange(core::settings::Find("video", "scaling"), &ApplyScaling);
}

// The deferred start-up work (core_startup_attach): run once, by the exe's entry point or the first DirectDrawCreate.
int (*g_deferred)(int) = nullptr;
std::atomic<int> g_deferredState{0}; // 0 not run, 1 running, 2 done
bool g_fullStartup = false;          // what g_deferred returned: the full start-up (not the editor's wrapper only)
bool g_atExeEntry = false;           // the deferred work is running from the exe's entry point hook

} // namespace

extern "C" int core_startup_ensure(void)
{
    int expected = 0;
    if (g_deferredState.compare_exchange_strong(expected, 1)) {
        g_fullStartup = g_deferred ? g_deferred(0) != 0 : false;
        g_deferredState.store(2);
    }
    else {
        while (g_deferredState.load() != 2) { // another thread is running it: wait for it
            Sleep(1);
        }
    }
    return g_fullStartup;
}

extern "C" int core_startup_at_exe_entry(void)
{
    return g_atExeEntry ? 1 : 0;
}

extern "C" {
void *g_core_entry_original = nullptr;

__attribute__((used)) void core_startup_on_entry(void)
{
    g_atExeEntry = true; // the start-up work below runs here, before any of the game's code
    const int full = core_startup_ensure();
    g_atExeEntry = false;
    if (!full) {
        return; // the editor: only the logging wrapper, nothing else at its start
    }
    core_log("exe entry point reached (loader lock released); system timer resolution %u us",
             core_timer_resolution_us());
    core_dpi_apply("exe entry point");
    // The modules, power and priority the game starts with; the game runs on this thread.
    core::diag::env::Start();
    core::diag::env::RegisterThread(core::diag::env::Thread::Game);
    core::diag::stall::RegisterThread(core::diag::stall::Thread::Game);
    core::diag::stall::Start();
    if (core_config_get()->high_resolution_timer) {
        core_timer_begin();
    }
}

__attribute__((naked)) void core_startup_entry_detour(void)
{
    __asm__ volatile("pushal\n\t"
                     "call _core_startup_on_entry\n\t"
                     "popal\n\t"
                     "jmp *_g_core_entry_original\n\t");
}
}

namespace {

void *ExeEntryPoint()
{
    auto *base = reinterpret_cast<BYTE *>(GetModuleHandleW(nullptr));
    auto *dos = reinterpret_cast<IMAGE_DOS_HEADER *>(base);
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return nullptr;
    }
    auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.AddressOfEntryPoint == 0) {
        return nullptr;
    }
    return base + nt->OptionalHeader.AddressOfEntryPoint;
}

// ---------------------------------------------------------------------------------------------
// CreateWindowExA hook

using CreateWindowExA_fn = HWND(WINAPI *)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE,
                                          LPVOID);
CreateWindowExA_fn g_createWindowExA = nullptr;
CreateWindowExA_fn g_directCreateWindowExA = nullptr; // user32's own when a shim stands in front of it (else nullptr)
std::atomic<int> g_windowsLogged{0};
constexpr int kMaxWindowsLogged = 16;

HWND WINAPI CreateWindowExA_detour(DWORD exStyle, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                   HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    void *caller = __builtin_return_address(0);
    core_dpi_apply("first CreateWindowExA (entry hook did not run)");
    core::display::BeforeCreateWindow(caller, parent, &exStyle, &style, &title); // an unattended run's window
    // The emulated backend's window covers the monitor: a top-level window goes straight to user32, past a
    // compatibility shim's wrapper (GOG's layer re-centres a window that does not fit the work area after creating
    // it; 0.2.0 item 9). The logging wrapper backend keeps the layer, as the game without us.
    const bool direct = !parent && g_directCreateWindowExA && core_config_get()->backend == CORE_BACKEND_EMULATED;
    HWND hwnd = (direct ? g_directCreateWindowExA : g_createWindowExA)(exStyle, cls, title, style, x, y, w, h, parent,
                                                                        menu, inst, param);
    if (!parent && g_windowsLogged++ < kMaxWindowsLogged) {
        char atom[16];
        if (IS_INTRESOURCE(cls)) {
            wsprintfA(atom, "#%u", static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(cls)));
            cls = atom;
        }
        char where[MAX_PATH + 40];
        core_log("CreateWindowExA(class=\"%s\" title=\"%s\" style=0x%lx ex=0x%lx x=%d y=%d w=%d h=%d) -> %p  caller=%s",
                 cls ? cls : "", title ? title : "", style, exStyle, x, y, w, h, static_cast<void *>(hwnd),
                 core_describe_address(caller, where, sizeof(where)));
        core_dpi_log_window(hwnd, "created");
    }
    core::display::AfterCreateWindow(caller, parent, hwnd);
    return hwnd;
}

} // namespace

extern "C" void core_startup_attach(void *module, int (*deferred)(int in_loader_lock), int static_load)
{
    (void)module;
    core::diag::InstallExceptionLog(); // first: everything after it is covered
    core::diag::background::ReadEnvironment(); // an unattended run, in the background or not (kernel32 only)
    g_deferred = deferred;
    void *entry = static_load ? ExeEntryPoint() : nullptr;
    if (entry && core_hook_install("exe entry point", entry, reinterpret_cast<void *>(&core_startup_entry_detour),
                                   &g_core_entry_original)) {
        return; // the rest at the entry point, after the loader lock
    }
    // No entry point hook (static load), or loaded later with LoadLibrary (only the offline tests, which create
    // windows before DirectDrawCreate): everything now, under the loader lock, as in 0.1.3 (our files stay in the
    // game folder; nothing of shell32 here).
    if (static_load) {
        core_log("startup: exe entry point %s; the start-up work runs in DllMain", entry ? "hook failed" : "not found");
    }
    int expected = 0;
    if (g_deferredState.compare_exchange_strong(expected, 1)) {
        g_fullStartup = deferred ? deferred(1) != 0 : false;
        g_deferredState.store(2);
    }
}

extern "C" void core_startup_install_hooks(void)
{
    AttachCoreSettings();
    const core_config *cfg = core_config_get();
    // The smoke test's background mode (refused here, before any window, when it cannot be had).
    core::diag::background::Start(core_game()->background_runs != 0, cfg->backend == CORE_BACKEND_EMULATED,
                                  cfg->present != CORE_PRESENT_ORIGINAL);
    if (cfg->backend == CORE_BACKEND_EMULATED) {
        core::display::InstallHooks(); // inactive until the emulated DirectDraw sets a mode
    }
    if (!core_hook_install_api("CreateWindowExA", L"user32.dll", "CreateWindowExA",
                               reinterpret_cast<void *>(&CreateWindowExA_detour),
                               reinterpret_cast<void **>(&g_createWindowExA))) {
        core::diag::background::RefuseIfOn("the CreateWindowExA hook is not installed");
    }
    // Behind a shim the hook sits on the shim's function and user32's own is untouched: callable directly. Without
    // one, user32's own is the hooked function itself (calling it would come back here): nullptr.
    void *real = core_real_export(L"user32.dll", "CreateWindowExA");
    void *seen = reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "CreateWindowExA"));
    g_directCreateWindowExA = real && real != seen ? reinterpret_cast<CreateWindowExA_fn>(real) : nullptr;
}

extern "C" void core_startup_detach(void)
{
    core_timer_end();
    core_hook_remove_all();
}
