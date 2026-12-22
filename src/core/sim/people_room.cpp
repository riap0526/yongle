// Whether the held figure records are freed when a city is loaded (people_room.h).
#include "core/sim/people_room.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstring>
#include <cwchar>

namespace core::sim::people_room {
namespace {

constexpr const wchar_t *kRunVariable = L"IMPRESSIONS_PEOPLE_ROOM";

// The variable as a test runner gives it: "reclaim", "original" or "" (not set or other). A traced run pads every
// variable with spaces to one length (several hundred characters), so the buffer is large.
const wchar_t *RunAsks()
{
    constexpr DWORD kChars = 1024;
    static wchar_t v[kChars];
    const DWORD n = GetEnvironmentVariableW(kRunVariable, v, kChars);
    if (n == 0 || n >= kChars) {
        return L"";
    }
    std::size_t len = std::wcslen(v);
    while (len > 0 && v[len - 1] == L' ') {
        v[--len] = 0;
    }
    if (std::wcscmp(v, L"reclaim") == 0) {
        return L"reclaim";
    }
    return std::wcscmp(v, L"original") == 0 ? L"original" : L"";
}

} // namespace

Choice Choose(bool automatic)
{
    const wchar_t *asked = RunAsks();
    if (automatic) {
        const bool reclaim = std::wcscmp(asked, L"reclaim") == 0;
        return {reclaim, reclaim ? "an automatic run that asks for it"
                                 : "an automatic run: always original unless the run asks"};
    }
    if (std::wcscmp(asked, L"original") == 0) {
        // A game started by a script whose whole run is compared with another (both must be the original game).
        return {false, "a game started by hand that asks for the original"};
    }
    return {true, "a game started by hand"};
}

} // namespace core::sim::people_room
