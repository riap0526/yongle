// Function hooks for the whole DLL, built on MinHook. Every hook -- system APIs in core, game functions later
// from games/<game>/ -- is installed through here, so all of them are logged the same way and removed together.
//
// Threading: install hooks during start-up (DllMain or the exe entry hook) or from the game thread; the
// functions are not meant to be called concurrently. Installing only calls kernel32 and ntdll (MinHook allocates the
// trampolines, briefly suspends the other threads and patches code), so it is allowed under the loader lock;
// the detours themselves must not assume they run outside it unless the hooked function guarantees that.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Hooks target so that calls go to detour; *original receives a pointer that calls the unhooked function.
   name is only for the log. Returns nonzero on success (the hook is then enabled); else *original is as it was:
   nullptr, or the function itself where the caller starts with that and calls it whether hooked or not. */
int core_hook_install(const char *name, void *target, void *detour, void **original);

/* Same for an exported function of a module that is already loaded (e.g. L"user32.dll", "CreateWindowExA"). */
int core_hook_install_api(const char *name, const wchar_t *module, const char *proc, void *detour, void **original);

/* The function a module itself exports, read from its export table (not through GetProcAddress, which a Windows
   compatibility shim such as GOG's DWM8And16BitMitigation layer redirects to its own code, e.g. AcGenral.dll).
   nullptr when the module is not loaded or does not export proc; a forwarded export falls back to GetProcAddress. */
void *core_real_export(const wchar_t *module, const char *proc);

/* Logs every import of the main executable whose address is not the named DLL's own export: what a compatibility
   shim (the Windows application compatibility layer) redirects, and where to. Read only. Returns how many. */
int core_hook_log_shimmed_imports(void);

/* Nonzero when target was hooked through core_hook_install (and not removed since). */
int core_hook_is_installed(const void *target);

/* What stands at target: nonzero when it was hooked through core_hook_install (and not removed since) and its first
   bytes are still the ones that left there. *detour: the function its calls go to; before: its first 8 bytes as they
   were just before the hook. */
int core_hook_find(const void *target, const void **detour, unsigned char before[8]);

/* Disables and removes one hook installed through core_hook_install: a feature that installs a set of hooks as a whole
   takes back the ones already in when a later one fails. Nonzero when it was removed. */
int core_hook_remove(void *target);

/* Disables and removes every hook. Only for DLL unload (FreeLibrary); on process exit nothing is restored. */
void core_hook_remove_all(void);

#ifdef __cplusplus
}
#endif
