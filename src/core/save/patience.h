// Another program (a virus scanner, a backup, a cloud drive) may have a file open just when a save needs it, and be done a
// moment later; what a won mission leaves for the later ones is saved only once. So a step that fails for that is tried
// again, every 50 ms. One Patience belongs to a whole save, which waits about a second at most, all its steps together:
// the game stands still meanwhile, and Windows gives the same error (access denied) for a file in use that is to be
// replaced as for one that may not be written at all, which stays so.
#pragma once

#include <windows.h>

namespace core::save {

// The Windows error of a step that failed because another program has the file: open, or a view of it mapped.
inline bool InUse(DWORD error)
{
    return error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || error == ERROR_ACCESS_DENIED ||
           error == ERROR_USER_MAPPED_FILE;
}

class Patience {
public:
    static constexpr double kMost = 1000; // milliseconds

    // The step until it is done (true), or cannot be: its error is the last one then. most: no more waiting for this step
    // once the save has waited so long, so that a later one still can. The time of the failed tries counts: a network
    // drive may take long to say no.
    template <typename Do> bool Try(Do step, double most = kMost)
    {
        for (;;) {
            const double from = Now();
            if (step()) {
                return true;
            }
            const DWORD error = GetLastError();
            if (!InUse(error) || waited_ >= most) {
                SetLastError(error);
                return false;
            }
            Sleep(50);
            waited_ += Now() - from;
        }
    }
    double Waited() const { return waited_; }

private:
    static double Now()
    {
        LARGE_INTEGER count{}, frequency{};
        QueryPerformanceCounter(&count);
        QueryPerformanceFrequency(&frequency);
        return static_cast<double>(count.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
    }
    double waited_ = 0;
};

} // namespace core::save
