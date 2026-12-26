#include "core/settings.h"

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <string>

#include "core/app.h"
#include "ui/controls.h"
#include "ui/sale_options.h"
#include "ui/trading.h"

void FindSettings(const wchar_t* trainerDir) {
    auto exists = [](const std::wstring& f) { return GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES; };
    std::wstring here = trainerDir, path = here + L"CDSTrainer.ini";
    wchar_t base[MAX_PATH] = L"";
    if (!exists(path) && exists(here + L"CDTrainer.ini"))
        path = here + L"CDTrainer.ini";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
    if (n && n < MAX_PATH - 32) {
        std::wstring dir = std::wstring(base) + L"\\Car Dealer Simulator Trainer", now = dir + L"\\CDSTrainer.ini";
        CreateDirectoryW(dir.c_str(), nullptr);
        DWORD a = GetFileAttributesW(dir.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) {
            path = now;
            if (!exists(now))
                for (auto& old : {dir + L"\\CDTrainer.ini", here + L"CDSTrainer.ini", here + L"CDTrainer.ini"}) {
                    if (!exists(old))
                        continue;
                    if (CopyFileW(old.c_str(), now.c_str(), TRUE)) {
                        DeleteFileW(old.c_str());
                        Log("Settings moved to CDSTrainer.ini in AppData");
                    } else
                        path = old;
                    break;
                }
        }
    }
    swprintf(g_app.iniPath, MAX_PATH + 32, L"%ls", path.c_str());
}

int IniInt(const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(L"Settings", key, def, g_app.iniPath);
}

void IniSet(const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(L"Settings", key, v.c_str(), g_app.iniPath);
}

std::wstring IniStr(const wchar_t* key) {
    wchar_t b[512];
    GetPrivateProfileStringW(L"Settings", key, L"", b, 512, g_app.iniPath);
    return b;
}

void SaveSettings() {
    IniSet(L"Wash", std::to_wstring(IsOn(g_editControls.wash)));
    IniSet(L"Body", std::to_wstring(IsOn(g_editControls.body)));
    IniSet(L"Repair", std::to_wstring(IsOn(g_editControls.repair)));
    IniSet(L"Plates", std::to_wstring(IsOn(g_editControls.plates)));
    IniSet(L"Fuel", std::to_wstring(IsOn(g_editControls.fuel)));
    IniSet(L"Photos", std::to_wstring(IsOn(g_editControls.photos)));
    IniSet(L"Mileage", std::to_wstring(IsOn(g_editControls.mileage)));
    IniSet(L"UnlimitedOdometer", std::to_wstring(IsOn(g_extraControls.odometer)));
    IniSet(L"EndlessFuel", std::to_wstring(IsOn(g_extraControls.endlessFuel)));
    IniSet(L"StrongWash", std::to_wstring(IsOn(g_extraControls.strongWash)));
    IniSet(L"InstantAcceleration", std::to_wstring(IsOn(g_extraControls.fullSpeed)));
    IniSet(L"HoldOffers", std::to_wstring(IsOn(g_dealControls.hold)));
    IniSet(L"TabletApps", std::to_wstring(IsOn(g_extraControls.tablet)));
    IniSet(L"SellOnSite", std::to_wstring(IsOn(g_tradeControls.sellSite)));
    IniSet(L"SellOnline", std::to_wstring(IsOn(g_tradeControls.sellOnline)));
    IniSet(L"SellHaggling", std::to_wstring(Haggling()));
    IniSet(L"SellMinimum", std::to_wstring(SellMinimum()));
    IniSet(L"UnloadTrucks", std::to_wstring(IsOn(g_extraControls.trucks)));
    IniSet(L"TakeSafes", std::to_wstring(IsOn(g_extraControls.safes)));
    IniSet(L"KeepLockpicks", std::to_wstring(IsOn(g_extraControls.lockpicks)));
    IniSet(L"InstantUnlock", std::to_wstring(IsOn(g_extraControls.unlock)));
    IniSet(L"NegotiateBuying", std::to_wstring(IsOn(g_tradeControls.buying)));
    IniSet(L"NegotiateSelling", std::to_wstring(IsOn(g_tradeControls.selling)));
    IniSet(L"SaleFixed", std::to_wstring(IsOn(g_adControls.fixed)));
    IniSet(L"SaleLeasing", std::to_wstring(IsOn(g_adControls.leasing)));
    IniSet(L"SaleOnline", std::to_wstring(IsOn(g_adControls.online)));
    IniSet(L"SaleWarranty", std::to_wstring(IsOn(g_adControls.warranty)));
    IniSet(L"SaleParking", std::to_wstring(IsOn(g_adControls.park)));
    IniSet(L"SalePhotos", std::to_wstring(IsOn(g_adControls.photos)));
    IniSet(L"KeepShowroomFull", std::to_wstring(IsOn(g_showroomControls.keepFull)));
    IniSet(L"ReputationTimes", std::to_wstring(Times(g_extraControls.reputation)));
    IniSet(L"CustomerTimes", std::to_wstring(Times(g_extraControls.customers)));
    IniSet(L"TransporterTimes", std::to_wstring(Times(g_extraControls.trips)));
    IniSet(L"WalkSpeedTimes", std::to_wstring(Times(g_extraControls.speed)));
    IniSet(L"JumpHeightTimes", std::to_wstring(Times(g_extraControls.jump)));
}
