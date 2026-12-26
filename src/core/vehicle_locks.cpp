#include "core/vehicle_locks.h"

#include <windows.h>

#include <cwchar>
#include <set>
#include <string>
#include <vector>

#include "core/app.h"

std::set<std::wstring> g_own;

void LoadOwn() {
    std::vector<wchar_t> b(65536);
    GetPrivateProfileStringW(L"LockedVehicles", nullptr, L"", b.data(), (DWORD)b.size(), g_app.iniPath);
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1)
        g_own.insert(k);
}

void SetOwn(const std::wstring& id, bool on) {
    if (on)
        g_own.insert(id);
    else
        g_own.erase(id);
    WritePrivateProfileStringW(L"LockedVehicles", id.c_str(), on ? L"1" : nullptr, g_app.iniPath);
}
