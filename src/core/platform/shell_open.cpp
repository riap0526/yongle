#include "core/platform/shell_open.h"

#include "core/diag/background.h"
#include "core/log.h"

#include <cstdint>
#include <memory>
#include <new>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <objbase.h>

namespace core::platform {
namespace {

struct Request {
    std::wstring target;
    const char *what;
    void (*done)(bool ok, unsigned tag);
    unsigned tag;
};

DWORD WINAPI OpenThread(void *p)
{
    const std::unique_ptr<Request> r(static_cast<Request *>(p));
    if (core::diag::background::Autorun()) { // nobody asked for it, and it would come in front of whoever is there
        core_log("shell: %s %ls: not opened, an unattended run", r->what, r->target.c_str());
        if (r->done) {
            r->done(true, r->tag);
        }
        return 0;
    }
    using Exec = HINSTANCE(WINAPI *)(HWND, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, int);
    using Init = HRESULT(WINAPI *)(void *, DWORD);
    HMODULE ole = LoadLibraryW(L"ole32.dll"); // ShellExecute wants COM on its thread
    auto init = ole ? reinterpret_cast<Init>(reinterpret_cast<void *>(GetProcAddress(ole, "CoInitializeEx"))) : nullptr;
    if (init) {
        init(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    }
    HMODULE shell = LoadLibraryW(L"shell32.dll");
    auto exec = shell ? reinterpret_cast<Exec>(reinterpret_cast<void *>(GetProcAddress(shell, "ShellExecuteW")))
                      : nullptr;
    const intptr_t result =
        exec ? reinterpret_cast<intptr_t>(exec(nullptr, L"open", r->target.c_str(), nullptr, nullptr, SW_SHOWNORMAL))
             : 0;
    const bool ok = result > 32; // ShellExecute: 32 and below are errors
    core_log("shell: %s %ls -> %ld%s", r->what, r->target.c_str(), static_cast<long>(result), ok ? "" : " (failed)");
    if (r->done) {
        r->done(ok, r->tag);
    }
    return 0;
}

} // namespace

bool ShellOpen(const wchar_t *target, const char *what, void (*done)(bool ok, unsigned tag), unsigned tag)
{
    Request *r = new (std::nothrow) Request{target, what, done, tag};
    HANDLE t = r ? CreateThread(nullptr, 0, &OpenThread, r, 0, nullptr) : nullptr;
    if (!t) {
        core_log("shell: %s: no thread (error %lu)", what, GetLastError());
        delete r;
        return false;
    }
    CloseHandle(t);
    return true;
}

} // namespace core::platform
