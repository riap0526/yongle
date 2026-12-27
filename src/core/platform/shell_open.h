// Opens a folder in Explorer or a web page in the player's browser, as a double click in Explorer would (ShellExecute).
// This only hands the path or the address to Windows: nothing here connects to the internet.
#pragma once

namespace core::platform {

// Any thread. On a thread of its own (Windows may take seconds). what: for the log ("open folder"). done, when given,
// is called on that thread with tag: ok false when Windows could not open it (ok true says only that Windows took it,
// not that something appeared on the screen). false: not started (done is not called). Logged. In an unattended run
// (core/diag/background Autorun) nothing is opened: only the log line, and done as if Windows took it.
bool ShellOpen(const wchar_t *target, const char *what, void (*done)(bool ok, unsigned tag) = nullptr,
               unsigned tag = 0);

} // namespace core::platform
