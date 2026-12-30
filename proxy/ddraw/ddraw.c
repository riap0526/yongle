/*
 * Proxy ddraw.dll -- the DLL's entry point, the same for every game.
 *
 * The games this engine is for import exactly one function from DDRAW.dll:
 * DirectDrawCreate. This DLL is loaded from the game directory instead of the
 * system copy. Depending on our settings file it returns our own DirectDraw
 * (src/core/ddraw/ddraw_emu, the default) or loads the real system ddraw.dll
 * behind the logging wrapper (src/core/ddraw/ddraw_wrap). The log is
 * ddraw_proxy.log in our files' folder (src/core/platform/files: the game
 * folder, or Documents\My Games\<the game's folder name> when the game folder
 * is protected).
 *
 * The game this build is for is known only through core/game.h: game_info()
 * comes from the game layer (src/games/<game>/game.cpp), chosen at build time.
 *
 * The real DLL is loaded lazily on the first call, never inside DllMain
 * (loader lock). DllMain only keeps the log in memory and installs the
 * start-up hooks (src/core/startup.h); the rest (our files' folder, the log,
 * the settings, the game's hooks) runs at the exe's entry point.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/config.h"
#include "core/ddraw/ddraw_emu.h"
#include "core/ddraw/ddraw_wrap.h"
#include "core/game.h"
#include "core/log.h"
#include "core/platform/affinity.h"
#include "core/platform/exe_identity.h"
#include "core/settings/not_saved.h"
#include "core/platform/files.h"
#include "core/platform/timing.h"
#include "core/startup.h"

static HMODULE g_real;
static HMODULE g_self;
static core_DirectDrawCreate_fn g_real_create;

/* Loads the system ddraw.dll by absolute path so we never load ourselves. */
static BOOL load_real(void)
{
    char path[MAX_PATH];
    static const char name[] = "\\ddraw.dll";
    UINT len, i;

    if (g_real_create)
        return TRUE;

    /* For a 32-bit process on 64-bit Windows this resolves to SysWOW64 via
       file system redirection. */
    len = GetSystemDirectoryA(path, MAX_PATH);
    if (len == 0 || len + sizeof(name) > MAX_PATH) {
        core_log("GetSystemDirectoryA failed (err %lu)", GetLastError());
        return FALSE;
    }
    for (i = 0; i < sizeof(name); i++)
        path[len + i] = name[i];

    g_real = LoadLibraryA(path);
    if (!g_real) {
        core_log("LoadLibraryA(%s) failed (err %lu)", path, GetLastError());
        return FALSE;
    }
    g_real_create = (core_DirectDrawCreate_fn)GetProcAddress(g_real, "DirectDrawCreate");
    if (!g_real_create) {
        core_log("GetProcAddress(DirectDrawCreate) failed (err %lu)", GetLastError());
        return FALSE;
    }
    core_log("loaded real ddraw: %s at %p, DirectDrawCreate=%p",
             path, (void *)g_real, (void *)g_real_create);
    return TRUE;
}

/* The start-up work after DllMain (core/startup.h): our files' folder, the log, the settings, the hooks. Returns
   nonzero for the full start-up, 0 for the editor (logging wrapper only). */
static int deferred_start(int in_loader_lock)
{
    const core_game_info *game = core_game();

    core_files_decide(game->folder, in_loader_lock);
    core_log_open_folder(core_files_folder(), "ddraw_proxy.log");
    core_files_log();
    core_config_load(g_self);
    /* A game's separate editor (Emperor: EmperorEdit.exe, which the main menu starts) loads this DLL from the game
       folder too: the real DirectDraw behind the logging wrapper and nothing else, so it runs as without the DLL. */
    if (game->editor_exe && game->editor_exe()) {
        DisableThreadLibraryCalls(g_self);
        core_config_force_system_backend();
        core_log("startup: the game's editor: only the logging wrapper around the real DirectDraw (no display "
                 "hooks, no game hooks)");
        return 0;
    }
    /* Which exe this is (log). */
    core_exe_check();
    /* Before every hook: work that changes the game's code where hooks check bytes (moving tables). */
    if (game->before_hooks)
        game->before_hooks(!in_loader_lock && core_startup_at_exe_entry());
    core_startup_install_hooks();
    if (game->attach)
        game->attach();
    /* A notice when it is not the exe this version is tested with, now that the language is chosen. */
    core_exe_tell_untested();
    /* A notice when the settings file could not be read, and from now on when it could not be written. */
    core_settings_notices();
    return 1;
}

HRESULT WINAPI DirectDrawCreate(GUID *guid, void **dd, IUnknown *outer)
{
    void *caller = __builtin_return_address(0);

    core_startup_ensure(); /* normally done already (the exe's entry point, or DllMain) */

    /* Our settings file's video.backend: our own DirectDraw (default) or the
       real one behind the logging wrapper, for comparison. */
    if (core_config_get()->backend == CORE_BACKEND_EMULATED)
        return core_ddraw_emu_create(guid, dd, outer, caller);
    if (!load_real())
        return E_FAIL;
    return core_ddraw_create(g_real_create, guid, dd, outer, caller);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        /* Thread notifications stay on: DLL_THREAD_ATTACH puts each new thread on the original processor mask
           (core/platform/affinity). */
        /* Our files' folder is decided after the loader lock (shell32, AccessCheck; core/platform/files.h): until
           then the log is kept in memory. */
        g_self = inst;
        core_game_set(game_info());
        core_log_begin_buffer();
        core_log("%s %s (ddraw proxy: emulated DirectDraw + SDL3 output thread, or logging "
                 "wrapper) attached (module %p, pid %lu, exe %s)",
                 core_game()->product, core_game()->version, (void *)inst, GetCurrentProcessId(),
                 GetCommandLineA());
        if (core_game()->register_settings)
            core_game()->register_settings();
        core_startup_attach(inst, deferred_start, reserved != NULL);
        break;
    case DLL_THREAD_ATTACH:
        core_affinity_thread_attach();
        break;
    case DLL_THREAD_DETACH:
        core_affinity_thread_detach();
        break;
    case DLL_PROCESS_DETACH:
        core_ddraw_write_summary(reserved ? "process exit" : "DLL unload");
        core_log("ddraw proxy detaching%s", reserved ? " (process exit)" : "");
        /* On FreeLibrary the hooks must go before our code is unmapped; on process exit they stay. The timer
           resolution is normally given back when game_main returns; this is the fallback. */
        if (!reserved)
            core_startup_detach();
        else
            core_timer_end();
        /* On process exit the system unloads the real DLL itself. */
        if (!reserved && g_real)
            FreeLibrary(g_real);
        core_log_close();
        break;
    }
    return TRUE;
}
