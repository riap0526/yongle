// Our own entry points that the game reaches without going through the exe's import table (the methods of the
// DirectDraw objects we hand it) report themselves to core/reimpl's tripwire here, so that a comparison of a replaced
// function also sees a call into them. Header only: what reports needs nothing of core/reimpl linked in. Nothing is
// set (and the check is one load) unless the tripwire is installed.
#pragma once

namespace core::reimpl {

inline void (*volatile g_ownEntry)() = nullptr;

inline void OwnEntry()
{
    if (void (*f)() = g_ownEntry) {
        f();
    }
}

} // namespace core::reimpl
