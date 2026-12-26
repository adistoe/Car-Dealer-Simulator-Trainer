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
    swprintf(g_iniPath, MAX_PATH + 32, L"%ls", path.c_str());
}

int IniInt(const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(L"Settings", key, def, g_iniPath);
}

void IniSet(const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(L"Settings", key, v.c_str(), g_iniPath);
}

std::wstring IniStr(const wchar_t* key) {
    wchar_t b[512];
    GetPrivateProfileStringW(L"Settings", key, L"", b, 512, g_iniPath);
    return b;
}

void SaveSettings() {
    IniSet(L"Wash", std::to_wstring(IsOn(hWash)));
    IniSet(L"Body", std::to_wstring(IsOn(hBody)));
    IniSet(L"Repair", std::to_wstring(IsOn(hRepair)));
    IniSet(L"Plates", std::to_wstring(IsOn(hPlates)));
    IniSet(L"Fuel", std::to_wstring(IsOn(hFuel)));
    IniSet(L"Photos", std::to_wstring(IsOn(hPhoto)));
    IniSet(L"Mileage", std::to_wstring(IsOn(hKm)));
    IniSet(L"UnlimitedOdometer", std::to_wstring(IsOn(hOdo)));
    IniSet(L"EndlessFuel", std::to_wstring(IsOn(hEndless)));
    IniSet(L"StrongWash", std::to_wstring(IsOn(hSoap)));
    IniSet(L"InstantAcceleration", std::to_wstring(IsOn(hAccel)));
    IniSet(L"HoldOffers", std::to_wstring(IsOn(hHold)));
    IniSet(L"TabletApps", std::to_wstring(IsOn(hTablet)));
    IniSet(L"SellOnSite", std::to_wstring(IsOn(hSellSite)));
    IniSet(L"SellOnline", std::to_wstring(IsOn(hSellOnline)));
    IniSet(L"SellHaggling", std::to_wstring(Haggling()));
    IniSet(L"SellMinimum", std::to_wstring(SellMinimum()));
    IniSet(L"UnloadTrucks", std::to_wstring(IsOn(hTrucks)));
    IniSet(L"TakeSafes", std::to_wstring(IsOn(hSafes)));
    IniSet(L"KeepLockpicks", std::to_wstring(IsOn(hPicks)));
    IniSet(L"InstantUnlock", std::to_wstring(IsOn(hUnlock)));
    IniSet(L"NegotiateBuying", std::to_wstring(IsOn(hBuying)));
    IniSet(L"NegotiateSelling", std::to_wstring(IsOn(hSelling)));
    IniSet(L"SaleFixed", std::to_wstring(IsOn(hFixed)));
    IniSet(L"SaleLeasing", std::to_wstring(IsOn(hLeasing)));
    IniSet(L"SaleOnline", std::to_wstring(IsOn(hOnline)));
    IniSet(L"SaleWarranty", std::to_wstring(IsOn(hWarranty)));
    IniSet(L"SaleParking", std::to_wstring(IsOn(hSalePark)));
    IniSet(L"SalePhotos", std::to_wstring(IsOn(hSalePhotos)));
    IniSet(L"KeepShowroomFull", std::to_wstring(IsOn(hShow)));
    IniSet(L"ReputationTimes", std::to_wstring(Times(hRep)));
    IniSet(L"CustomerTimes", std::to_wstring(Times(hCrowd)));
    IniSet(L"TransporterTimes", std::to_wstring(Times(hTrip)));
    IniSet(L"WalkSpeedTimes", std::to_wstring(Times(hSpeed)));
    IniSet(L"JumpHeightTimes", std::to_wstring(Times(hJump)));
}
