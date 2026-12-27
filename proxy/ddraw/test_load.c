/*
 * Smoke test for the proxy: loads the given ddraw.dll by path, calls
 * DirectDrawCreate(NULL, &dd, NULL) and releases the object. Does not create
 * a window, set a cooperative level or change the display mode. Also the
 * DLL's headers: they must not say that it has no exception handlers, or list
 * the ones it has (core/diag/guard puts one of its own into the chain).
 * Usage: test_load.exe <path-to-proxy-ddraw.dll>
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

typedef HRESULT (WINAPI *DirectDrawCreate_fn)(void *guid, void **dd, void *outer);

static int OwnHandlersAllowed(HMODULE mod)
{
    const BYTE *base = (const BYTE *)mod;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    DWORD config = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG].VirtualAddress;

    if (nt->OptionalHeader.DllCharacteristics & IMAGE_DLLCHARACTERISTICS_NO_SEH) {
        return 0;
    }
    return config == 0 || ((const IMAGE_LOAD_CONFIG_DIRECTORY32 *)(base + config))->SEHandlerCount == 0;
}

int main(int argc, char **argv)
{
    HMODULE mod;
    DirectDrawCreate_fn create;
    void **dd = NULL;
    HRESULT hr;
    char name[MAX_PATH];

    if (argc < 2) {
        fprintf(stderr, "usage: %s <ddraw.dll>\n", argv[0]);
        return 2;
    }
    mod = LoadLibraryA(argv[1]);
    if (!mod) {
        printf("LoadLibrary failed: %lu\n", GetLastError());
        return 1;
    }
    GetModuleFileNameA(mod, name, MAX_PATH);
    printf("loaded %s at %p\n", name, (void *)mod);

    if (!OwnHandlersAllowed(mod)) {
        printf("its headers do not allow the exception handler of core/diag/guard\n");
        return 1;
    }
    printf("its headers allow exception handlers of its own\n");

    create = (DirectDrawCreate_fn)GetProcAddress(mod, "DirectDrawCreate");
    if (!create) {
        printf("GetProcAddress(DirectDrawCreate) failed: %lu\n", GetLastError());
        return 1;
    }
    hr = create(NULL, (void **)&dd, NULL);
    printf("DirectDrawCreate hr=0x%08lX obj=%p\n", (unsigned long)hr, (void *)dd);
    if (SUCCEEDED(hr) && dd) {
        /* IUnknown::Release is vtable slot 2. */
        typedef ULONG (WINAPI *Release_fn)(void *self);
        Release_fn release = (Release_fn)((void **)*dd)[2];
        printf("Release -> %lu\n", release(dd));
    }
    FreeLibrary(mod);
    return SUCCEEDED(hr) ? 0 : 1;
}
