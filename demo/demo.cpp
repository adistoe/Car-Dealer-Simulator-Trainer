// Draws the real trainer window with invented vehicles and saves it as a picture.
#include <windows.h>
#include <commctrl.h>

#include <cstdio>
#include <string>

#include "core/app.h"
#include "loader/loader_api.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/vehicle_table.h"

extern "C" bool CoreStart(LoaderApi* api);

static WNDPROC g_old;

static LRESULT CALLBACK Tall(HWND h, UINT m, WPARAM w, LPARAM l) {
    LRESULT r = CallWindowProcW(g_old, h, m, w, l);
    if (m == WM_GETMINMAXINFO)
        ((MINMAXINFO*)l)->ptMaxTrackSize = {5000, 5000};
    return r;
}

static bool Direct(void (*fn)(void*), void* ctx, uint32_t) {
    fn(ctx);
    return true;
}

int wmain(int n, wchar_t** a) {  // folder, client width, client height, language
    if (n < 5)
        return 1;
    SetEnvironmentVariableW(L"APPDATA", a[1]);
    g_app.instance = GetModuleHandleW(nullptr);
    static LoaderApi api{};
    api.version = 1;
    api.RunOnMain = Direct;
    swprintf(api.dir, MAX_PATH, L"%ls\\", a[1]);
    api.winX = api.winY = 0;
    std::wstring ini = std::wstring(a[1]) + L"\\Car Dealer Simulator Trainer";
    CreateDirectoryW(ini.c_str(), nullptr);
    ini += L"\\CDSTrainer.ini";
    DeleteFileW(ini.c_str());
    for (auto k : {L"Open0", L"Open3", L"Open4"})
        WritePrivateProfileStringW(L"Settings", k, L"1", ini.c_str());
    for (auto k : {L"Open1", L"Open2", L"Open5", L"Open6"})
        WritePrivateProfileStringW(L"Settings", k, L"0", ini.c_str());
    WritePrivateProfileStringW(L"Settings", L"Language", a[4], ini.c_str());
    WritePrivateProfileStringW(L"LockedVehicles", L"A10000", L"1", ini.c_str());
    if (!CoreStart(&api))
        return 2;
    g_old = (WNDPROC)SetWindowLongPtrW(g_window.main, GWLP_WNDPROC, (LONG_PTR)Tall);
    RECT r{0, 0, _wtoi(a[2]), _wtoi(a[3])};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(g_window.main, nullptr, -20000, -20000, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    Sleep(2500);
    for (int i = 0; i < (int)g_table.rows.size(); i++) {
        auto& c = g_table.snapshot.cars[g_table.rows[i]];
        if (c.id == L"A80000" || c.id == L"G10000")
            ListView_SetCheckState(g_listControls.table, i, TRUE);
    }
    SendMessageW(g_window.main, WM_TIMER, TM_AFTER, 0);
    Sleep(1000);
    RedrawWindow(g_window.main, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Sleep(1000);  // until the redrawn content is on the screen
    RECT c;
    GetClientRect(g_window.main, &c);
    HDC s = GetDC(nullptr), m = CreateCompatibleDC(s);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), c.right, -c.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits;
    HBITMAP b = CreateDIBSection(s, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    SelectObject(m, b);
    BOOL ok = PrintWindow(g_window.main, m, 3);
    GdiFlush();
    BITMAPFILEHEADER h{0x4D42, (DWORD)(54 + c.right * c.bottom * 4), 0, 0, 54};
    FILE* f = _wfopen((std::wstring(a[1]) + L"\\shot.bmp").c_str(), L"wb");
    fwrite(&h, 14, 1, f);
    fwrite(&bi.bmiHeader, 40, 1, f);
    fwrite(bits, 4, (size_t)c.right * c.bottom, f);
    fclose(f);
    wprintf(L"%ld x %ld, ok %d, dpi %d\n", c.right, c.bottom, ok, g_theme.dpi);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}
