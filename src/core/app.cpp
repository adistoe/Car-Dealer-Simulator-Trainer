#include "core/app.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <functional>

#include "loader/loader_api.h"

LoaderApi* g_api;
HINSTANCE g_self;
wchar_t g_logPath[MAX_PATH + 32], g_iniPath[MAX_PATH + 32];

void Log(const char* fmt, ...) {
    FILE* f = _wfopen(g_logPath, L"a");
    if (!f)
        return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fclose(f);
}

static void Trampoline(void* c) {
    (*(std::function<void()>*)c)();
}

bool RunOnMain(std::function<void()> fn, UINT ms) {
    return g_api->RunOnMain(Trampoline, &fn, ms);
}
