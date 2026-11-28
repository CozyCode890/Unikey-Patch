#pragma once

namespace uk {

// True if the command line asks for a ukpatch command (UniKeyNT.exe --get ...)
// instead of starting UniKey. Safe to call from DllMain (no allocations
// beyond the stack, kernel32 only).
bool isCliCommandLine();

// Runs the command and exits the process. Called in place of UniKey's entry
// point, after the loader has finished.
[[noreturn]] void cliEntry();

}  // namespace uk
