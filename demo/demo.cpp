// Draws the real trainer window with invented vehicles and saves it as a picture.
#include "game.h"

namespace game {
static Snapshot DemoSnapshot() {
    Snapshot s;
    s.dlc = true;

    struct D {
        const wchar_t *id, *name, *type, *color, *state;
        Lock lock;
        int place;
        const char* spot;
        double dist;
        bool garage, service, fresh;
        double cond;
    };

    const D d[] = {
        {L"A10000", L"Kestrel Nova", L"Sedan", L"Black", L"Ohio", L_FREE, -1, "", 32, false, false, false, .40},
        {L"A80000", L"Vesper Gale", L"Sedan", L"Green", L"NY", L_FREE, ZONE_SIDE, "1", 85, false, false, false, .62},
        {L"G10000", L"Orion Regal", L"Bus", L"Gray", L"", L_FREE, PLACE_GARAGE, "", -1, true, false, true, .55},
        {L"T10000", L"Tow Truck", L"", L"White", L"Minnesota", L_FREE, -1, "", 67, false, true, false, .81},
        {L"T20000", L"Tow Transporter", L"", L"Gold", L"Ohio", L_FREE, -1, "", 76, false, true, false, .77},
        {L"A20000", L"Kestrel Regent", L"SUV", L"Silver", L"NY", L_FOR_SALE, PLACE_SHOWROOM, "2", 30, false, false,
         false, 1},
        {L"A30000", L"Orion Pulse", L"Coupe", L"Red", L"Minnesota", L_IN_USE, -1, "", 42, false, false, false, .48},
        {L"A40000", L"Orion Summit", L"Muscle Car", L"Navy blue", L"", L_CUSTOMER, -1, "", 50, false, false, false,
         .35},
        {L"A60000", L"Alder Wagon", L"Wagon", L"White", L"NY", L_NOT_ON_MAP, -1, "", -1, false, false, false, .44}};
    int n = 0;
    for (auto& x : d) {
        Car c;
        c.id = x.id;
        c.name = x.name;
        c.type = x.type;
        c.color = x.color;
        c.state = x.state;
        c.lock = x.lock;
        c.place = x.place;
        c.spot = x.spot;
        c.dist = x.dist;
        c.garage = x.garage;
        c.service = x.service;
        c.fresh = x.fresh;
        c.condition = x.cond;
        c.paint = std::min(1.0, x.cond * .9 + .1);
        c.body = std::min(1.0, x.cond * 1.1);
        c.parts = std::min(1.0, x.cond * .95 + .05);
        c.rating = x.cond * .9;
        c.fuel = .16 + .07 * n;
        c.year = 1994 + 2 * n;
        c.km = x.fresh ? 0 : 123456 - 9870 * n;
        c.value = 2540 + 1830 * n;
        c.photos = x.lock == L_FOR_SALE ? 6 : 0;
        c.plate = false;
        c.slots = 23;
        n++;
        s.cars.push_back(c);
    }
    s.areas = {{ZONE_FRONT, 14, 5},      {ZONE_SIDE, 8, 6},      {ZONE_TUNING, 6, 0},
               {ZONE_WAREHOUSE, 10, 7},  {PLACE_SHOWROOM, 5, 4}, {PLACE_OFFICE, 1, 1},
               {PLACE_WHOLESALER, 1, 0}, {PLACE_GARAGE, 50, 49}, {PLACE_TRANSPORTER, 7, 7}};
    return s;
}
}  // namespace game

#define TakeSnapshot DemoSnapshot

static BOOL Hidden(HWND w, int s) {
    if (GetParent(w))
        return (ShowWindow)(w, s);
    SetWindowPos(w, nullptr, -20000, -20000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    return (ShowWindow)(w, SW_SHOWNOACTIVATE);
}

#define ShowWindow(w, s) Hidden(w, s)
#define SetForegroundWindow(w) ((void)(w))
#include "core.cpp"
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

int wmain(int n, wchar_t** a) {  // folder, client width, client height
    if (n < 4)
        return 1;
    SetEnvironmentVariableW(L"APPDATA", a[1]);
    g_self = GetModuleHandleW(nullptr);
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
start:
    if (!CoreStart(&api))
        return 2;
    g_old = (WNDPROC)SetWindowLongPtrW(g_wnd, GWLP_WNDPROC, (LONG_PTR)Tall);
    RECT r{0, 0, _wtoi(a[2]), _wtoi(a[3])};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(g_wnd, nullptr, -20000, -20000, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    Sleep(2500);
    for (int i = 0; i < (int)g_rows.size(); i++) {
        auto& c = g_snap.cars[g_rows[i]];
        if (c.id == L"A80000" || c.id == L"G10000")
            ListView_SetCheckState(hList, i, TRUE);
    }
    SendMessageW(g_wnd, WM_TIMER, TM_AFTER, 0);
    Sleep(1000);
    RedrawWindow(g_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Sleep(1000);  // until the redrawn content is on the screen
    RECT c;
    GetClientRect(g_wnd, &c);
    HDC s = GetDC(nullptr), m = CreateCompatibleDC(s);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), c.right, -c.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits;
    HBITMAP b = CreateDIBSection(s, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    SelectObject(m, b);
    BOOL ok = PrintWindow(g_wnd, m, 3);
    GdiFlush();
    BITMAPFILEHEADER h{0x4D42, (DWORD)(54 + c.right * c.bottom * 4), 0, 0, 54};
    FILE* f = _wfopen((std::wstring(a[1]) + L"\\shot.bmp").c_str(), L"wb");
    fwrite(&h, 14, 1, f);
    fwrite(&bi.bmiHeader, 40, 1, f);
    fwrite(bits, 4, c.right * c.bottom, f);
    fclose(f);
    wprintf(L"%ld x %ld, ok %d, dpi %d\n", c.right, c.bottom, ok, g_dpi);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);
}
