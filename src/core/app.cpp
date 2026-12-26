#include "core/app.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <functional>

#include "loader/loader_api.h"
#include "win/handles.h"

App g_app;

void Log(const char* fmt, ...) {
    win::File file(_wfopen(g_app.logPath, L"a"));
    FILE* f = file.get();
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
}

static void Trampoline(void* c) {
    (*(std::function<void()>*)c)();
}

bool RunOnMain(std::function<void()> fn, UINT ms) {
    return g_app.loader->RunOnMain && g_app.loader->RunOnMain(Trampoline, &fn, ms);
}
