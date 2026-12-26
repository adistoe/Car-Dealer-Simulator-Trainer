// Points the settings to an empty temporary file and clears the lists stored in it.
#pragma once
#include <windows.h>

#include "core/app.h"
#include "core/pending_repairs.h"
#include "core/sale_queue.h"
#include "core/vehicle_locks.h"
#include "ui/vehicle_table.h"

struct TempIni {
    TempIni() {
        wchar_t dir[MAX_PATH];
        GetTempPathW(MAX_PATH, dir);
        GetTempFileNameW(dir, L"cds", 0, g_app.iniPath);
        Forget();
    }

    ~TempIni() {
        DeleteFileW(g_app.iniPath);
        g_app.iniPath[0] = 0;
    }

    TempIni(const TempIni&) = delete;
    TempIni& operator=(const TempIni&) = delete;

    // As after a restart: only the file is left.
    static void Forget() {
        g_saleQueue = {};
        g_own.clear();
        g_pending.clear();
        g_table.snapshot = {};
    }
};
