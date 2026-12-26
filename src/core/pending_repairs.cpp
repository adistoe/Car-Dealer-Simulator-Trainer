#include "core/pending_repairs.h"

#include <windows.h>

#include <cwchar>
#include <map>
#include <string>
#include <vector>

#include "core/app.h"

std::map<std::wstring, Pending> g_pending;

void SetPending(const std::wstring& id, int flags) {
    if (flags)
        g_pending[id] = {flags, 0};
    else
        g_pending.erase(id);
    WritePrivateProfileStringW(L"FinishAfterGarage", id.c_str(), flags ? std::to_wstring(flags).c_str() : nullptr,
                               g_app.iniPath);
}

void LoadPending() {
    std::vector<wchar_t> b(32768);
    GetPrivateProfileStringW(L"FinishAfterGarage", nullptr, L"", b.data(), (DWORD)b.size(), g_app.iniPath);
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1) {
        int f = (int)GetPrivateProfileIntW(L"FinishAfterGarage", k, 0, g_app.iniPath);
        if (f)
            g_pending[k] = {f, 0};
    }
}
