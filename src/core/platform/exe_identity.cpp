// Which exe the game is (exe_identity.h).
#include "core/platform/exe_identity.h"

#include "core/game.h"
#include "core/lang/cjk/utf8.h"
#include "core/lang/strings.h"
#include "core/log.h"
#include "core/output/sdl_output.h"
#include "core/platform/sha256.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace {

using core::sha256::Finish;
using core::sha256::Sha;
using core::sha256::Update;

bool g_tested = false;
std::string g_untested; // the name of the exe that is not the tested one

// The exe's PE time stamp, from the loaded image (the exe is never relocated).
DWORD TimeStamp()
{
    const BYTE *base = reinterpret_cast<const BYTE *>(GetModuleHandleW(nullptr));
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    return nt->Signature == IMAGE_NT_SIGNATURE ? nt->FileHeader.TimeDateStamp : 0;
}

} // namespace

namespace core::exe {

void Sha256(const void *data, std::size_t size, char hex[65])
{
    core::sha256::Of(data, size, hex);
}

bool Sha256File(const wchar_t *path, char hex[65], std::uint64_t *size)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    Sha s;
    static unsigned char buf[64 * 1024]; // start-up only, one thread
    bool ok = true;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(f, buf, sizeof(buf), &got, nullptr)) {
            ok = false;
            break;
        }
        if (got == 0) {
            break;
        }
        Update(s, buf, got);
    }
    CloseHandle(f);
    if (!ok) {
        return false;
    }
    if (size) {
        *size = s.bytes;
    }
    Finish(s, hex);
    return true;
}

bool Check()
{
    const core_game_info *game = core_game();
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        core_log("exe: the exe's path is not known; its SHA-256 is not checked");
        return g_tested = false;
    }
    const wchar_t *name = path;
    for (const wchar_t *p = path; *p; ++p) {
        if (*p == L'\\' || *p == L'/') {
            name = p + 1;
        }
    }
    char nameUtf8[MAX_PATH];
    if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, nameUtf8, sizeof(nameUtf8), nullptr, nullptr)) {
        std::snprintf(nameUtf8, sizeof(nameUtf8), "the exe");
    }
    char hex[65];
    std::uint64_t size = 0;
    const DWORD t0 = GetTickCount();
    if (!Sha256File(path, hex, &size)) {
        core_log("exe: %s cannot be read (error %lu); its SHA-256 is not checked", nameUtf8, GetLastError());
        return g_tested = false;
    }
    core_log("exe: %s, %llu bytes, time stamp 0x%08lx, SHA-256 %s (%lu ms)", nameUtf8,
             static_cast<unsigned long long>(size), static_cast<unsigned long>(TimeStamp()), hex,
             static_cast<unsigned long>(GetTickCount() - t0));
    if (!game->exe_sha256 || !game->exe_sha256[0]) {
        return g_tested = true; // the game layer names no tested exe (offline tests)
    }
    g_tested = std::strcmp(hex, game->exe_sha256) == 0;
    if (g_tested) {
        core_log("exe: this is the %s (what %s is made and tested with)", game->exe_label, game->product);
        return true;
    }
    core_log("exe: not the %s that %s is made and tested with (its SHA-256 is %s). An exe changed by another tool (widescreen, "
             "resolution or animation fixes, other mods) or another release may keep some of %s's features from "
             "working, or make them work differently; the game's own checks below decide what is installed.",
             game->exe_label, game->product, game->exe_sha256, game->product);
    g_untested = nameUtf8;
    return false;
}

void TellUntested()
{
    if (g_untested.empty()) {
        return;
    }
    const core_game_info *game = core_game();
    const core::lang::Str notice{"notice.untested_exe", "Untested {0}: {1} was made for the {2}. With a patched exe, "
                                                        "some features may not work."};
    const char *const target =
        game->exe_label_key ? core::lang::Tr(core::lang::Str(game->exe_label_key, game->exe_label)) : game->exe_label;
    std::string shown = core::lang::Format(notice, g_untested, game->product, target);
    if (core::lang::cjk::Classify(shown) == core::lang::cjk::Kind::NeedsFont) { // letters the output's line does not have
        shown = core::lang::FormatPattern(notice.english, g_untested, game->product, game->exe_label);
    }
    core::output::SetNoticeFromFirstFrame(shown.c_str(), 20000);
}

bool Tested()
{
    return g_tested;
}

} // namespace core::exe

extern "C" int core_exe_check(void)
{
    return core::exe::Check() ? 1 : 0;
}

extern "C" void core_exe_tell_untested(void)
{
    core::exe::TellUntested();
}
