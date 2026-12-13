#pragma once
// Tiny crash-diagnostics helper (no JUCE dependency).
//  * fidiuTrace("text")   appends a timestamped line to  %TEMP%\FidiuSplitEQ-trace.log  (Windows)  - only for failures now (editor creation exception, font rejected); no start-up breadcrumbs any more.
//  * fidiuInstallCrashLogger()  (Windows only) logs the offset inside THIS plug-in's module of any access violation / illegal instruction
//    raised from our own code, plus a short call stack as module offsets. Offsets can be resolved with the PDB of the same build.
// The log is truncated when it grows past ~256 KB. Nothing here ever throws.
void fidiuTrace(const char* msg) noexcept;
void fidiuInstallCrashLogger() noexcept;
// Runs fn(ctx) and returns false if it raised a hardware exception (access violation...). Windows: SEH __try/__except; elsewhere: plain call.
bool fidiuGuardedCall(void (*fn)(void*), void* ctx) noexcept;
