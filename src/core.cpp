// CDTrainerCore.dll - Mod-Fenster. Laeuft im Spiel, wird vom Lader ein- und ausgehaengt.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <cstdarg>
#include <deque>
#include <functional>
#include <set>
#include "loader_api.h"
#include "game.h"

static const wchar_t* VERSION = L"v0.1.0";
static LoaderApi* g_api;
static HINSTANCE g_self;
static HWND g_wnd, hList, hStatus, hBar, hParts;
static HWND hWash, hBody, hRepair, hPlates, hKm;
static HFONT g_font;
static HANDLE g_uiThread;
static wchar_t g_logPath[MAX_PATH + 32];
static game::Snapshot g_snap;
static std::deque<std::wstring> g_queue;
static game::Options g_opt;
static int g_total, g_changed, g_skipped, g_failed;
static std::map<std::wstring, std::wstring> g_result;
static bool g_filling;

static const UINT WM_TRAINER_STOP = WM_APP + 0x3B0;
enum { ID_LIST = 100, ID_REFRESH, ID_DIAG, ID_RELOAD, ID_SEL, ID_ALL, ID_PSEL, ID_PALL, ID_PARTS, ID_CHECK, ID_CANCEL_JOB };
enum { T_STEP = 1, T_AFTER = 2 };

static void Log(const char* fmt, ...) {
    FILE* f = _wfopen(g_logPath, L"a"); if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
}

static void Trampoline(void* c) { (*(std::function<void()>*)c)(); }
static bool RunOnMain(std::function<void()> fn, UINT ms = 15000) { return g_api->RunOnMain(Trampoline, &fn, ms); }

static void Status(const std::wstring& s) { SetWindowTextW(hStatus, s.c_str()); }
static HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD st, int x, int y, int w, int h, int id, DWORD ex = 0) {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | st, x, y, w, h, g_wnd, (HMENU)(INT_PTR)id, g_self, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE); return c;
}
static std::wstring Pct(double v) { wchar_t b[16]; swprintf(b, 16, L"%d %%", (int)std::floor(v * 100 + 0.0001)); return b; }

static std::set<std::wstring> Checked() {
    std::set<std::wstring> r;
    for (int i = 0; i < ListView_GetItemCount(hList) && i < (int)g_snap.cars.size(); i++)
        if (ListView_GetCheckState(hList, i)) r.insert(g_snap.cars[i].id);
    return r;
}
static void Fill(const std::set<std::wstring>& keep) {
    g_filling = true;
    SendMessageW(hList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(hList);
    for (int i = 0; i < (int)g_snap.cars.size(); i++) {
        const game::Car& c = g_snap.cars[i];
        std::wstring kit = !c.slots ? L"?" : c.race == c.slots ? L"Race" : c.sport == c.slots ? L"Sport" : !c.race && !c.sport ? L"Serie" : L"gemischt";
        auto res = g_result.find(c.id);
        std::wstring st = !c.lock.empty() ? c.lock : res != g_result.end() ? res->second : L"bereit";
        wchar_t km[32], dist[32] = L"\u2013", yr[16];
        swprintf(km, 32, L"%.0f", c.km); swprintf(yr, 16, L"%d", c.year);
        if (c.dist >= 0) swprintf(dist, 32, L"%.0f m", c.dist);
        std::wstring cols[] = {c.name, yr, dist, Pct(c.score), Pct(c.paint), Pct(c.body), Pct(c.parts), kit, c.plate ? L"neu" : L"alt", km, st};
        LVITEMW it{}; it.mask = LVIF_TEXT; it.iItem = i; it.pszText = (wchar_t*)cols[0].c_str();
        ListView_InsertItem(hList, &it);
        for (int k = 1; k < 11; k++) ListView_SetItemText(hList, i, k, (wchar_t*)cols[k].c_str());
        if (c.lock.empty() && keep.count(c.id)) ListView_SetCheckState(hList, i, TRUE);
    }
    SendMessageW(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, nullptr, TRUE);
    g_filling = false;
}
static bool Refresh(bool quiet = false) {
    std::set<std::wstring> keep = Checked();
    game::Snapshot s;
    if (!RunOnMain([&] { s = game::TakeSnapshot(); })) { Status(L"Das Spiel antwortet gerade nicht (l\u00E4dt es?). Versuch es gleich noch einmal."); return false; }
    g_snap = s;
    Fill(keep);
    if (!s.err.empty()) { Log("%s", s.err.c_str()); Status(game::W(s.err)); return false; }
    int free = 0; for (auto& c : g_snap.cars) free += c.lock.empty();
    if (!quiet) Status(std::to_wstring(g_snap.cars.size()) + L" eigene Fahrzeuge, davon " + std::to_wstring(free) + L" bearbeitbar. " +
                       (s.dlc ? L"" : L"Sport-/Race-Teile sind ohne Tuning-DLC nicht verf\u00FCgbar."));
    return true;
}

static void Busy(bool b) {
    for (int id : {ID_REFRESH, ID_DIAG, ID_RELOAD, ID_SEL, ID_ALL, ID_PSEL, ID_PALL}) EnableWindow(GetDlgItem(g_wnd, id), !b);
    EnableWindow(GetDlgItem(g_wnd, ID_CANCEL_JOB), b);
    ShowWindow(hBar, b ? SW_SHOW : SW_HIDE);
}
static bool IsOn(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }

static void Start(bool all, bool partsOnly) {
    game::Options o; int mode = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    o.parts = mode < 0 ? 0 : mode;
    o.wash = !partsOnly && IsOn(hWash); o.body = !partsOnly && IsOn(hBody); o.repair = !partsOnly && IsOn(hRepair);
    o.plates = !partsOnly && IsOn(hPlates); o.mileage = !partsOnly && IsOn(hKm);
    if (partsOnly && o.parts == game::PARTS_KEEP) { Status(L"W\u00E4hle zuerst unter \u201ETeile\u201C Serie, Sport oder Race."); return; }
    std::set<std::wstring> sel = Checked();
    if (!Refresh(true)) return;
    if (o.parts >= game::PARTS_SPORT && !g_snap.dlc) { Status(L"Sport- und Race-Teile geh\u00F6ren zum Tuning-DLC, das hier nicht aktiv ist."); return; }
    g_queue.clear();
    for (auto& c : g_snap.cars) if (c.lock.empty() && (all || sel.count(c.id))) g_queue.push_back(c.id);
    if (g_queue.empty()) { Status(all ? L"Kein bearbeitbares Fahrzeug gefunden." : L"Hake links mindestens ein Fahrzeug an."); return; }
    if (all) {
        std::wstring t = std::to_wstring(g_queue.size()) + L" Fahrzeuge bearbeiten?\n\nFahrzeuge, die zum Verkauf stehen, werden nicht angefasst.";
        if (o.parts != game::PARTS_KEEP) t += L"\nBisher eingebaute Teile werden ersetzt und kommen nicht ins Lager.";
        if (o.mileage) t += L"\nDer Kilometerstand wird auf 0 gesetzt.";
        if (MessageBoxW(g_wnd, t.c_str(), L"Alle Fahrzeuge", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) { g_queue.clear(); return; }
    }
    g_opt = o; g_total = (int)g_queue.size(); g_changed = g_skipped = g_failed = 0; g_result.clear();
    Log("Start: %d Fahrzeuge, Teile-Modus %d, waschen %d Karosserie %d reparieren %d Kennzeichen %d km %d", g_total, o.parts, o.wash, o.body, o.repair, o.plates, o.mileage);
    SendMessageW(hBar, PBM_SETRANGE32, 0, g_total); SendMessageW(hBar, PBM_SETPOS, 0, 0);
    Busy(true); KillTimer(g_wnd, T_AFTER); SetTimer(g_wnd, T_STEP, 50, nullptr);
}
static void Finish(const wchar_t* head) {
    KillTimer(g_wnd, T_STEP); g_queue.clear(); Busy(false);
    std::wstring s = head + std::to_wstring(g_changed) + L" bearbeitet";
    if (g_skipped) s += L", " + std::to_wstring(g_skipped) + L" unver\u00E4ndert oder gesperrt";
    if (g_failed) s += L", " + std::to_wstring(g_failed) + L" mit Fehlern (siehe CDTrainer.log)";
    Status(s + L". Lackwerte aktualisiert das Spiel nach einigen Sekunden.");
    Refresh(true);
    SetTimer(g_wnd, T_AFTER, 7000, nullptr);
}
static void Step() {
    KillTimer(g_wnd, T_STEP);
    if (g_queue.empty()) { Finish(L"Fertig: "); return; }
    std::wstring id = g_queue.front(); g_queue.pop_front();
    std::wstring name = L"Fahrzeug"; for (auto& c : g_snap.cars) if (c.id == id) name = c.name;
    Status(L"Bearbeite " + name + L" (" + std::to_wstring(g_total - g_queue.size()) + L" von " + std::to_wstring(g_total) + L") \u2026");
    Log("%s [%s]", game::A(name).c_str(), game::A(id).c_str());
    game::Result r; game::Options o = g_opt;
    if (!RunOnMain([&] { r = game::Improve(id, o); })) { g_queue.clear(); g_failed++; Finish(L"Abgebrochen, das Spiel antwortet nicht: "); return; }
    g_result[id] = r.text;
    if (r.text.compare(0, 9, L"teilweise") == 0) g_failed++; else if (r.changed) g_changed++; else g_skipped++;
    SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
    SetTimer(g_wnd, T_STEP, 400, nullptr);           // dem Spiel zwischen zwei Fahrzeugen Luft lassen
}
static void RunDiagnose() {
    std::wstring p = std::wstring(g_api->dir) + L"CDTrainer-Diagnose.txt";
    FILE* f = _wfopen(p.c_str(), L"w"); if (!f) { Status(L"Die Diagnose-Datei l\u00E4sst sich nicht schreiben."); return; }
    fprintf(f, "Car Dealer Trainer %ls\n", VERSION);
    bool ok = RunOnMain([&] { game::Diagnose(f); }, 30000);
    fclose(f);
    Status(ok ? L"Diagnose gespeichert: CDTrainer-Diagnose.txt (im Trainer-Ordner)" : L"Das Spiel antwortet gerade nicht.");
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE: {
        g_wnd = h;
        hList = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP, 10, 10, 1080, 330, ID_LIST, WS_EX_CLIENTEDGE);
        ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
        const struct { const wchar_t* t; int w; } cols[] = {{L"Fahrzeug", 200}, {L"Baujahr", 60}, {L"Entfernung", 76}, {L"Gesamt", 60}, {L"Lack", 56}, {L"Karosserie", 74},
            {L"Technik", 62}, {L"Teile", 70}, {L"Kennz.", 56}, {L"km", 70}, {L"Status", 270}};
        for (int i = 0; i < 11; i++) { LVCOLUMNW c{}; c.mask = LVCF_TEXT | LVCF_WIDTH; c.pszText = (wchar_t*)cols[i].t; c.cx = cols[i].w; ListView_InsertColumn(hList, i, &c); }
        Ctl(L"BUTTON", L"Was soll gemacht werden?", BS_GROUPBOX, 10, 348, 520, 96, 0);
        hWash = Ctl(L"BUTTON", L"Waschen und polieren", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 370, 230, 20, ID_CHECK);
        hBody = Ctl(L"BUTTON", L"Karosserie und Rost", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 393, 230, 20, ID_CHECK);
        hRepair = Ctl(L"BUTTON", L"Reparieren (Teile, Fl\u00FCssigkeiten, Reifen)", BS_AUTOCHECKBOX | WS_TABSTOP, 260, 370, 262, 20, ID_CHECK);
        hPlates = Ctl(L"BUTTON", L"Kennzeichen wechseln", BS_AUTOCHECKBOX | WS_TABSTOP, 260, 393, 262, 20, ID_CHECK);
        hKm = Ctl(L"BUTTON", L"Kilometerstand auf 0 (z\u00E4hlt zur Gesamtwertung)", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 416, 400, 20, ID_CHECK);
        for (HWND c : {hWash, hBody, hRepair, hPlates}) SendMessageW(c, BM_SETCHECK, BST_CHECKED, 0);
        Ctl(L"BUTTON", L"Teile", BS_GROUPBOX, 540, 348, 550, 96, 0);
        hParts = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 554, 372, 240, 200, ID_PARTS);
        for (const wchar_t* t : {L"Vorhandene Teile behalten", L"Serienteile", L"Sport-Teile", L"Race-Teile"}) SendMessageW(hParts, CB_ADDSTRING, 0, (LPARAM)t);
        SendMessageW(hParts, CB_SETCURSEL, 0, 0);
        Ctl(L"BUTTON", L"Nur Teile: markierte", BS_PUSHBUTTON | WS_TABSTOP, 806, 370, 134, 28, ID_PSEL);
        Ctl(L"BUTTON", L"Nur Teile: alle", BS_PUSHBUTTON | WS_TABSTOP, 946, 370, 134, 28, ID_PALL);
        Ctl(L"STATIC", L"Die Auswahl gilt auch f\u00FCr die 100-%-Kn\u00F6pfe. Ersetzte Teile kommen nicht ins Lager.", SS_LEFT, 554, 410, 526, 20, 0);
        Ctl(L"BUTTON", L"Markierte auf 100 %", BS_DEFPUSHBUTTON | WS_TABSTOP, 10, 454, 190, 34, ID_SEL);
        Ctl(L"BUTTON", L"Alle auf 100 %", BS_PUSHBUTTON | WS_TABSTOP, 208, 454, 190, 34, ID_ALL);
        Ctl(L"BUTTON", L"Abbrechen", BS_PUSHBUTTON | WS_TABSTOP | WS_DISABLED, 406, 454, 100, 34, ID_CANCEL_JOB);
        Ctl(L"BUTTON", L"Aktualisieren", BS_PUSHBUTTON | WS_TABSTOP, 770, 454, 110, 34, ID_REFRESH);
        Ctl(L"BUTTON", L"Diagnose", BS_PUSHBUTTON | WS_TABSTOP, 886, 454, 96, 34, ID_DIAG);
        Ctl(L"BUTTON", L"Neu laden", BS_PUSHBUTTON | WS_TABSTOP, 988, 454, 102, 34, ID_RELOAD);
        hBar = Ctl(PROGRESS_CLASSW, L"", 0, 514, 463, 246, 16, 0); ShowWindow(hBar, SW_HIDE);
        hStatus = Ctl(L"STATIC", L"Lese Fahrzeuge \u2026", SS_LEFT | SS_NOPREFIX, 12, 498, 1076, 20, 0);
        SetTimer(h, T_AFTER, 200, nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wp == T_STEP) Step();
        else if (wp == T_AFTER) { KillTimer(h, T_AFTER); static bool first = true; Refresh(!first); first = false; }
        return 0;
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        if (n->hwndFrom != hList) break;
        if (n->code == LVN_ITEMCHANGING) {           // gesperrte Fahrzeuge lassen sich nicht anhaken
            NMLISTVIEW* v = (NMLISTVIEW*)lp;
            if (!g_filling && (v->uChanged & LVIF_STATE) && ((v->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2 &&
                v->iItem >= 0 && v->iItem < (int)g_snap.cars.size() && !g_snap.cars[v->iItem].lock.empty()) {
                Status(L"Dieses Fahrzeug wird nicht angefasst: " + g_snap.cars[v->iItem].lock); return TRUE; }
        }
        if (n->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)lp;
            if (d->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                size_t i = d->nmcd.dwItemSpec;
                if (i < g_snap.cars.size() && !g_snap.cars[i].lock.empty()) d->clrText = RGB(140, 140, 140);
                return CDRF_DODEFAULT;
            }
        }
        break;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_REFRESH: g_result.clear(); Refresh(); break;
        case ID_DIAG: RunDiagnose(); break;
        case ID_RELOAD: Status(L"Lade Mod neu \u2026"); g_api->RequestReload(); break;
        case ID_SEL: Start(false, false); break;
        case ID_ALL: Start(true, false); break;
        case ID_PSEL: Start(false, true); break;
        case ID_PALL: Start(true, true); break;
        case ID_CANCEL_JOB: Finish(L"Abgebrochen: "); break;
        }
        return 0;
    case WM_TRAINER_STOP: {
        RECT r; if (!IsIconic(h) && GetWindowRect(h, &r)) { g_api->winX = r.left; g_api->winY = r.top; }
        DestroyWindow(h); return 0;
    }
    case WM_CLOSE: ShowWindow(h, SW_MINIMIZE); return 0;    // erneuter Start von CDTrainer.exe zeigt es wieder
    case WM_DESTROY: KillTimer(h, T_STEP); KillTimer(h, T_AFTER); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static DWORD WINAPI UiThread(LPVOID ready) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    NONCLIENTMETRICSW ncm{}; ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = g_self; wc.lpszClassName = L"CDTrainerWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);
    DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, 1100, 526}; AdjustWindowRect(&r, st, FALSE);
    std::wstring title = std::wstring(L"Car Dealer Simulator \u2013 Fahrzeug-Trainer (") + VERSION + L")";
    HWND w = CreateWindowExW(WS_EX_TOPMOST, L"CDTrainerWnd", title.c_str(), st, g_api->winX, g_api->winY, r.right - r.left, r.bottom - r.top, nullptr, nullptr, g_self, nullptr);
    ShowWindow(w, SW_SHOW); SetForegroundWindow(w);
    SetEvent((HANDLE)ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) if (!IsDialogMessageW(w, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    UnregisterClassW(L"CDTrainerWnd", g_self);
    DeleteObject(g_font);
    return 0;
}

extern "C" __declspec(dllexport) bool CoreStart(LoaderApi* api) {
    if (!api || api->version != CDTRAINER_LOADER_API_VERSION) return false;
    g_api = api; game::Log = Log;
    swprintf(g_logPath, MAX_PATH + 32, L"%lsCDTrainer.log", api->dir);
    Log("Mod %ls gestartet", VERSION);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready, 0, nullptr);
    WaitForSingleObject(ready, 10000);
    CloseHandle(ready);
    return g_uiThread != nullptr;
}
extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread) return true;
    PostMessageW(g_wnd, WM_TRAINER_STOP, 0, 0);
    if (WaitForSingleObject(g_uiThread, 30000) != WAIT_OBJECT_0) { Log("Mod reagiert nicht, alte Version bleibt im Speicher"); return false; }
    CloseHandle(g_uiThread); g_uiThread = nullptr; Log("Mod entladen"); return true;
}
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = inst; DisableThreadLibraryCalls(inst); }
    return TRUE;
}
