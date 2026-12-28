// For the offline tests that run code of the player's own Emperor.exe 1.0.1.0: its image at its own address in this program
// (linked elsewhere: -Wl,--image-base). The exe is only read; nothing of it is started.
#pragma once

#include "core/platform/exe_identity.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace exe_image {

constexpr DWORD kImage = 0x400000, kImageSize = 0x1a64000; // its size, up to a whole page
constexpr DWORD kText = 0x401000, kTextEnd = 0x7a9000;     // the code
constexpr DWORD kFileEnd = 0x88e980;                       // the end of the data that the exe has bytes for

template <typename T> T &G(DWORD address)
{
    return *reinterpret_cast<T *>(address);
}

inline bool ReadAll(const char *path, std::vector<BYTE> *out)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    out->resize(GetFileSize(f, nullptr));
    DWORD got = 0;
    const bool ok = ReadFile(f, out->data(), static_cast<DWORD>(out->size()), &got, nullptr) && got == out->size();
    CloseHandle(f);
    return ok;
}

// Memory at 0x400000 can be taken in a new process only before its first instruction: this program starts itself again,
// with --child after its arguments, and returns what that one returned.
inline int StartAgain()
{
    std::wstring cmd = GetCommandLineW();
    cmd += L" --child";
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(path, cmd.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
        std::printf("FAIL  could not start again: error %lu\n", GetLastError());
        return 3;
    }
    DWORD code = 3;
    if (VirtualAllocEx(pi.hProcess, reinterpret_cast<void *>(kImage), kImageSize, MEM_RESERVE | MEM_COMMIT,
                       PAGE_EXECUTE_READWRITE) != reinterpret_cast<void *>(kImage)) {
        std::printf("FAIL  the image's address is taken: error %lu\n", GetLastError());
        TerminateProcess(pi.hProcess, 3);
    }
    else {
        ResumeThread(pi.hThread);
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

// In the program that StartAgain started.
inline bool Load(const char *path)
{
    std::vector<BYTE> file;
    char sha[65] = "";
    if (ReadAll(path, &file)) {
        core::exe::Sha256(file.data(), file.size(), sha);
    }
    if (std::strcmp(sha, "6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e") != 0) {
        std::printf("not Emperor.exe 1.0.1.0: %s\n", sha);
        return false;
    }
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(file.data());
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(file.data() + dos->e_lfanew);
    if (nt->OptionalHeader.ImageBase != kImage || nt->OptionalHeader.SizeOfImage > kImageSize) {
        return false;
    }
    const auto *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const DWORD n = std::min<DWORD>(s[i].SizeOfRawData, s[i].Misc.VirtualSize);
        std::memcpy(reinterpret_cast<BYTE *>(kImage) + s[i].VirtualAddress, file.data() + s[i].PointerToRawData, n);
    }
    return true;
}

// A function of the image is ours from now on (the same calling convention).
template <typename F> void Fake(DWORD address, F *function)
{
    BYTE *at = reinterpret_cast<BYTE *>(address);
    at[0] = 0xe9;
    const DWORD to = reinterpret_cast<DWORD>(function) - (address + 5);
    std::memcpy(at + 1, &to, 4);
}

} // namespace exe_image
