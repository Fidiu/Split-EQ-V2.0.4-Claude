#include "Diagnostics.h"
#include <cstdio>
#include <string>
#include <cstring>
#include <ctime>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>

namespace {
    struct CsHolder { CRITICAL_SECTION cs; CsHolder() { InitializeCriticalSection(&cs); } };
    CRITICAL_SECTION& lockCs() { static CsHolder* h = new CsHolder(); return h->cs; }   // never destroyed (plug-in unload order)
    bool getLogPath(wchar_t* out, DWORD cap) {
        wchar_t tmp[MAX_PATH] = {};
        const DWORD n = GetTempPathW(MAX_PATH, tmp);
        if (n == 0 || n >= MAX_PATH) return false;
        const wchar_t* name = L"FidiuSplitEQ-trace.log";
        if (wcslen(tmp) + wcslen(name) + 1 > cap) return false;
        wcscpy_s(out, cap, tmp); wcscat_s(out, cap, name);
        return true;
    }
    void writeLine(const char* msg) noexcept {
        wchar_t path[MAX_PATH + 40] = {};
        if (!getLogPath(path, (DWORD) (sizeof(path) / sizeof(path[0])))) return;
        FILE* f = nullptr;
        if (_wfopen_s(&f, path, L"ab") != 0 || f == nullptr) return;
        SYSTEMTIME st; GetLocalTime(&st);
        std::fprintf(f, "%02d:%02d:%02d.%03d [t%lu] %s\r\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, (unsigned long) GetCurrentThreadId(), msg);
        if (std::ftell(f) > 256 * 1024) { std::fclose(f); _wfopen_s(&f, path, L"wb"); if (f) std::fclose(f); return; }
        std::fclose(f);
    }
    HMODULE ourModule() {
        HMODULE m = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) &ourModule, &m);
        return m;
    }
    LONG CALLBACK vectoredHandler(PEXCEPTION_POINTERS ep) {
        if (ep == nullptr || ep->ExceptionRecord == nullptr) return EXCEPTION_CONTINUE_SEARCH;
        const DWORD code = ep->ExceptionRecord->ExceptionCode;
        if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_STACK_OVERFLOW
            && code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_ARRAY_BOUNDS_EXCEEDED && code != 0xC0000409 /*fail-fast*/)
            return EXCEPTION_CONTINUE_SEARCH;
        static thread_local bool busy = false;
        if (busy) return EXCEPTION_CONTINUE_SEARCH;
        busy = true;
        const HMODULE self = ourModule();
        const auto base = (ULONG_PTR) self;
        void* frames[24] = {};
        const USHORT n = RtlCaptureStackBackTrace(0, 24, frames, nullptr);
        // only report when our own module is on the stack (any other plug-in's benign first-chance exceptions are ignored)
        bool ours = false;
        for (USHORT i = 0; i < n; ++i) {
            HMODULE m = nullptr;
            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) frames[i], &m) && m == self) { ours = true; break; }
        }
        if (ours) {
            EnterCriticalSection(&lockCs());
            char line[1024];
            std::snprintf(line, sizeof(line), "EXCEPTION 0x%08lX at +0x%llX (module base 0x%llX) accessAddr=0x%llX",
                          (unsigned long) code, (unsigned long long) ((ULONG_PTR) ep->ExceptionRecord->ExceptionAddress - base), (unsigned long long) base,
                          (unsigned long long) (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2 ? ep->ExceptionRecord->ExceptionInformation[1] : 0));
            writeLine(line);
            std::string stack = "  stack(module+offset or abs):";
            char tmp[64];
            for (USHORT i = 0; i < n; ++i) {
                HMODULE m = nullptr;
                const bool in = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) frames[i], &m) && m == self;
                if (in) std::snprintf(tmp, sizeof(tmp), " +0x%llX", (unsigned long long) ((ULONG_PTR) frames[i] - base));
                else    std::snprintf(tmp, sizeof(tmp), " abs:%llX", (unsigned long long) (ULONG_PTR) frames[i]);
                stack += tmp;
            }
            writeLine(stack.c_str());
            LeaveCriticalSection(&lockCs());
        }
        busy = false;
        return EXCEPTION_CONTINUE_SEARCH;
    }
}

void fidiuTrace(const char* msg) noexcept {
    EnterCriticalSection(&lockCs());
    writeLine(msg != nullptr ? msg : "(null)");
    LeaveCriticalSection(&lockCs());
}

bool fidiuGuardedCall(void (*fn)(void*), void* ctx) noexcept {
    __try { fn(ctx); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void fidiuInstallCrashLogger() noexcept {
    static bool done = false;
    if (done) return;
    done = true;
    AddVectoredExceptionHandler(1, vectoredHandler);
    fidiuTrace("crash logger installed");
}

#else
void fidiuTrace(const char*) noexcept {}
void fidiuInstallCrashLogger() noexcept {}
bool fidiuGuardedCall(void (*fn)(void*), void* ctx) noexcept { fn(ctx); return true; }
#endif
