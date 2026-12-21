// CDTrainerCore.dll - the mod window. Runs inside the game; the loader attaches and detaches it.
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
#include "lang.h"

static const wchar_t* VERSION = L"v0.2.0";
static LoaderApi* g_api;
static HINSTANCE g_self;
static HWND g_wnd, hList, hStatus, hBar, hParts, hLang, hCurrent;
static HWND hWash, hBody, hRepair, hPlates, hKm, hOdo;
static HFONT g_font;
static HANDLE g_uiThread;
static wchar_t g_logPath[MAX_PATH + 32], g_iniPath[MAX_PATH + 32];
static game::Snapshot g_snap;
static std::deque<std::wstring> g_queue;
static game::Options g_opt;
static int g_total, g_changed, g_skipped, g_failed;
static double g_valueChange;
static std::map<std::wstring, std::wstring> g_result;
static bool g_filling, g_busy, g_first = true;

static std::wstring g_lastId;                                 // vehicle the player sits in or sat in last
static bool g_sitting, g_odoActive;
struct Pending { int flags; DWORD seen; };                    // garage cars to finish outside; flags: 1 wash, 2 body, 4 repair
static std::map<std::wstring, Pending> g_pending;
static std::vector<std::wstring> g_scoreIds;                  // vehicles for the game's own rating notification
static DWORD g_nextPoll;

static const UINT WM_TRAINER_STOP = WM_APP + 0x3B0;
enum { ID_LIST = 100, ID_REFRESH, ID_DIAG, ID_RELOAD, ID_SEL, ID_ALL, ID_PSEL, ID_PALL, ID_PARTS, ID_CHECK, ID_CANCEL_JOB, ID_CURRENT, ID_LANG, ID_ODO };
enum { TM_STEP = 1, TM_AFTER, TM_POLL };
static const int COLUMNS = 13;

static void Log(const char* fmt, ...) {
    FILE* f = _wfopen(g_logPath, L"a"); if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
}
static void Trampoline(void* c) { (*(std::function<void()>*)c)(); }
static bool RunOnMain(std::function<void()> fn, UINT ms = 15000) { return g_api->RunOnMain(Trampoline, &fn, ms); }

// ---------------------------------------------------------------- Settings (CDTrainer.ini)
static int IniInt(const wchar_t* key, int def) { return (int)GetPrivateProfileIntW(L"Settings", key, def, g_iniPath); }
static void IniSet(const wchar_t* key, const std::wstring& v) { WritePrivateProfileStringW(L"Settings", key, v.c_str(), g_iniPath); }
static std::wstring IniStr(const wchar_t* key) { wchar_t b[128]; GetPrivateProfileStringW(L"Settings", key, L"", b, 128, g_iniPath); return b; }
static void SetPending(const std::wstring& id, int flags) {
    if (flags) g_pending[id] = {flags, 0}; else g_pending.erase(id);
    WritePrivateProfileStringW(L"FinishAfterGarage", id.c_str(), flags ? std::to_wstring(flags).c_str() : nullptr, g_iniPath);
}
static void LoadPending() {
    std::vector<wchar_t> b(32768); GetPrivateProfileStringW(L"FinishAfterGarage", nullptr, L"", b.data(), (DWORD)b.size(), g_iniPath);
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1) { int f = (int)GetPrivateProfileIntW(L"FinishAfterGarage", k, 0, g_iniPath); if (f) g_pending[k] = {f, 0}; }
}

// ---------------------------------------------------------------- Window helpers
static void Status(const std::wstring& s) { SetWindowTextW(hStatus, s.c_str()); }
static HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD st, int x, int y, int w, int h, int id, DWORD ex = 0) {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | st, x, y, w, h, g_wnd, (HMENU)(INT_PTR)id, g_self, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE); return c;
}
// Controls whose text follows the selected language
static std::vector<std::pair<HWND, std::wstring>> g_texts;
static HWND TCtl(const wchar_t* cls, const wchar_t* text, DWORD st, int x, int y, int w, int h, int id) {
    HWND c = Ctl(cls, L"", st, x, y, w, h, id); g_texts.push_back({c, text}); return c;
}
static std::wstring Pct(double v) { return std::to_wstring((int)std::floor(v * 100 + 0.0001)) + L" %"; }
static std::wstring Num(double v) {                           // 1234567 -> 1'234'567
    std::wstring s = std::to_wstring((long long)std::llround(std::fabs(v)));
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, L"'");
    return (std::llround(v) < 0 ? L"-" : L"") + s;
}
static std::wstring Signed(double v) { return (std::llround(v) > 0 ? L"+" : L"") + Num(v); }
static bool IsOn(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }
static std::wstring NameById(const std::wstring& id) { for (auto& c : g_snap.cars) if (c.id == id) return c.name; return L""; }

static void ShowCurrent() {
    std::wstring n = g_lastId.empty() ? L"" : NameById(g_lastId);
    std::wstring s = n.empty() ? T(L"Current/last vehicle: unknown") : T(g_sitting ? L"Current vehicle: " : L"Last vehicle: ") + n;
    wchar_t old[256]; GetWindowTextW(hCurrent, old, 256);
    if (s != old) SetWindowTextW(hCurrent, s.c_str());
}

static std::set<std::wstring> Checked() {
    std::set<std::wstring> r;
    for (int i = 0; i < ListView_GetItemCount(hList) && i < (int)g_snap.cars.size(); i++)
        if (ListView_GetCheckState(hList, i)) r.insert(g_snap.cars[i].id);
    return r;
}
static std::wstring StateText(const game::Car& c) {
    if (c.lock != game::L_FREE) return T(game::W(game::LockText(c.lock)));
    auto res = g_result.find(c.id);
    if (res != g_result.end()) return res->second;
    if (c.garage) return T(g_pending.count(c.id) ? L"garage \u2013 wash follows after driving out" : L"garage \u2013 ready");
    return T(c.service ? L"service vehicle \u2013 only when ticked" : L"ready");
}
static void Fill(const std::set<std::wstring>& keep) {
    g_filling = true;
    int top = ListView_GetTopIndex(hList);
    SendMessageW(hList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(hList);
    for (int i = 0; i < (int)g_snap.cars.size(); i++) {
        const game::Car& c = g_snap.cars[i];
        std::wstring kit = !c.slots ? L"?" : c.race == c.slots ? L"Race" : c.sport == c.slots ? L"Sport" : T(!c.race && !c.sport ? L"stock" : L"mixed");
        std::wstring cols[COLUMNS] = {c.name, std::to_wstring(c.year), c.dist < 0 ? L"\u2013" : Num(c.dist) + L" m", Pct(c.condition), Pct(c.paint), Pct(c.body), Pct(c.parts), kit,
                                      T(c.plate ? L"new" : L"old"), Num(c.km), Num(c.value), Pct(c.rating), StateText(c)};
        LVITEMW it{}; it.mask = LVIF_TEXT; it.iItem = i; it.pszText = (wchar_t*)cols[0].c_str();
        ListView_InsertItem(hList, &it);
        for (int k = 1; k < COLUMNS; k++) ListView_SetItemText(hList, i, k, (wchar_t*)cols[k].c_str());
        if (c.lock == game::L_FREE && keep.count(c.id)) ListView_SetCheckState(hList, i, TRUE);
    }
    if (top > 0 && !g_snap.cars.empty()) { ListView_EnsureVisible(hList, (int)g_snap.cars.size() - 1, FALSE); ListView_EnsureVisible(hList, top, FALSE); }
    SendMessageW(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, nullptr, TRUE);
    g_filling = false;
}
static bool Refresh(bool quiet = false) {
    std::set<std::wstring> keep = Checked();
    game::Snapshot s;
    if (!RunOnMain([&] { s = game::TakeSnapshot(); })) { Status(T(L"The game is not responding right now (loading?). Try again in a moment.")); return false; }
    g_snap = s;
    Fill(keep); ShowCurrent();
    if (!s.err.empty()) { Log("%s", s.err.c_str()); Status(T(game::W(s.err))); return false; }
    int free = 0, garage = 0;
    for (auto& c : g_snap.cars) if (c.lock == game::L_FREE) { free++; garage += c.garage; }
    if (!quiet) Status(T(L"{0} own vehicles, {1} of them editable ({2} in the garage).", {std::to_wstring(g_snap.cars.size()), std::to_wstring(free), std::to_wstring(garage)}) +
                       (s.dlc ? L"" : T(L" Sport and race parts are not available without the tuning DLC.")));
    return true;
}

// ---------------------------------------------------------------- Language
static void ApplyLanguage() {
    int sel = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    std::wstring code;
    if (sel > 0) code = LANGS[sel - 1].code;
    else RunOnMain([&] { code = game::GameLanguage(); }, 5000);
    SelectLanguage(code);
    SetWindowTextW(g_wnd, (T(L"Car Dealer Simulator \u2013 Vehicle Trainer") + L" (" + VERSION + L")").c_str());
    for (auto& t : g_texts) SetWindowTextW(t.first, T(t.second).c_str());
    static const wchar_t* cols[COLUMNS] = {L"Vehicle", L"Year", L"Distance", L"Condition", L"Paint", L"Body", L"Technical", L"Parts", L"Plates", L"km", L"Value", L"Game rating", L"Status"};
    for (int i = 0; i < COLUMNS; i++) { std::wstring t = T(cols[i]); LVCOLUMNW c{}; c.mask = LVCF_TEXT; c.pszText = (wchar_t*)t.c_str(); ListView_SetColumn(hList, i, &c); }
    int p = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    SendMessageW(hParts, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Keep existing parts", L"Stock parts", L"Sport parts", L"Race parts"}) SendMessageW(hParts, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hParts, CB_SETCURSEL, p < 0 ? 0 : p, 0);
    SendMessageW(hLang, CB_RESETCONTENT, 0, 0);
    SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)T(L"As in game").c_str());
    for (auto& l : LANGS) SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)l.name);
    SendMessageW(hLang, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    g_result.clear();
}

// ---------------------------------------------------------------- Jobs
static void Busy(bool b) {
    g_busy = b;
    for (int id : {ID_REFRESH, ID_DIAG, ID_RELOAD, ID_SEL, ID_ALL, ID_PSEL, ID_PALL, ID_CURRENT, ID_LANG}) EnableWindow(GetDlgItem(g_wnd, id), !b);
    EnableWindow(GetDlgItem(g_wnd, ID_CANCEL_JOB), b);
    ShowWindow(hBar, b ? SW_SHOW : SW_HIDE);
}
enum Target { TICKED, ALL, CURRENT };
static void Start(Target target, bool partsOnly) {
    game::Options o; int mode = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    o.parts = mode < 0 ? 0 : mode;
    o.wash = !partsOnly && IsOn(hWash); o.body = !partsOnly && IsOn(hBody); o.repair = !partsOnly && IsOn(hRepair);
    o.plates = !partsOnly && IsOn(hPlates); o.mileage = !partsOnly && IsOn(hKm);
    if (partsOnly && o.parts == game::PARTS_KEEP) { Status(T(L"First choose stock, sport or race under \u201CParts\u201D.")); return; }
    std::set<std::wstring> sel = Checked();
    if (!Refresh(true)) return;
    if (o.parts >= game::PARTS_SPORT && !g_snap.dlc) { Status(T(L"Sport and race parts belong to the tuning DLC, which is not active here.")); return; }
    g_queue.clear();
    if (target == CURRENT) {
        if (g_lastId.empty()) { Status(T(L"No vehicle known yet. Get into the vehicle once while the trainer is running.")); return; }
        const game::Car* car = nullptr; for (auto& c : g_snap.cars) if (c.id == g_lastId) car = &c;
        if (!car) { Status(T(L"The last vehicle no longer exists in this save.")); return; }
        if (car->lock != game::L_FREE) { Status(T(L"This vehicle is not touched: ") + T(game::W(game::LockText(car->lock)))); return; }
        g_queue.push_back(g_lastId);
    } else for (auto& c : g_snap.cars)
        if (c.lock == game::L_FREE && (target == ALL ? !c.service : sel.count(c.id) > 0)) g_queue.push_back(c.id);
    if (g_queue.empty()) { Status(T(target == ALL ? L"No editable vehicle found." : L"Tick at least one vehicle on the left.")); return; }
    if (target == ALL) {
        std::wstring t = T(L"Edit {0} vehicles?\n\nVehicles that are for sale are not touched. Tow truck and tow transporter are left out.", {std::to_wstring(g_queue.size())});
        if (o.parts != game::PARTS_KEEP) t += T(L"\nInstalled parts are replaced and not returned to storage.");
        if (o.mileage) t += T(L"\nThe mileage is set to 0.");
        std::deque<std::wstring> q = g_queue; g_queue.clear(); g_busy = true;
        int a = MessageBoxW(g_wnd, t.c_str(), T(L"All vehicles").c_str(), MB_OKCANCEL | MB_ICONQUESTION);
        g_busy = false;
        if (a != IDOK) return;
        g_queue = q;
    }
    g_opt = o; g_total = (int)g_queue.size(); g_changed = g_skipped = g_failed = 0; g_valueChange = 0; g_result.clear(); g_scoreIds.clear();
    Log("Start: %d vehicles, parts mode %d, wash %d body %d repair %d plates %d mileage %d", g_total, o.parts, o.wash, o.body, o.repair, o.plates, o.mileage);
    SendMessageW(hBar, PBM_SETRANGE32, 0, g_total); SendMessageW(hBar, PBM_SETPOS, 0, 0);
    Busy(true); KillTimer(g_wnd, TM_AFTER); SetTimer(g_wnd, TM_STEP, 50, nullptr);
}
static void Finish(const wchar_t* head) {
    KillTimer(g_wnd, TM_STEP); g_queue.clear(); Busy(false);
    Refresh(true);
    Status(T(L"{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}. The game updates the paint after a few seconds.",
             {T(head), std::to_wstring(g_changed), std::to_wstring(g_skipped), std::to_wstring(g_failed), Signed(g_valueChange)}));
    SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
}
static std::wstring ResultText(const game::Result& r) {
    using R = game::Result;
    if (r.kind == R::LOCKED) return T(game::W(game::LockText(r.lock)));
    if (r.kind == R::FAILED) return T(L"failed: ") + game::W(r.err);
    std::wstring s = r.kind == R::PARTIAL ? T(L"partly done: ") + game::W(r.err) : T(r.kind == R::DONE ? L"done" : L"nothing to do");
    if (std::llround(r.after - r.before)) s += L", " + T(L"value") + L" " + Signed(r.after - r.before);
    if (r.washLater) s += L", " + T(L"wash follows after driving out");
    if (r.noParts) s += L", " + T(L"parts not possible for this model");
    return s;
}
static void Step() {
    KillTimer(g_wnd, TM_STEP);
    if (g_queue.empty()) { Finish(L"Finished"); return; }
    std::wstring id = g_queue.front(), name = NameById(id); g_queue.pop_front();
    Status(T(L"Working on {0} ({1} of {2}) \u2026", {name, std::to_wstring(g_total - g_queue.size()), std::to_wstring(g_total)}));
    Log("%s [%s]", game::A(name).c_str(), game::A(id).c_str());
    game::Result r; game::Options o = g_opt; bool notify = g_total <= 3;
    if (!RunOnMain([&] { if (notify) game::ScoreCheck(id, true); r = game::Improve(id, o); })) { g_failed++; Finish(L"Cancelled, the game is not responding"); return; }
    g_result[id] = ResultText(r);
    if (r.kind == game::Result::PARTIAL || r.kind == game::Result::FAILED) { g_failed++; if (!r.err.empty()) Log("  %s", r.err.c_str()); }
    else if (r.kind == game::Result::DONE || r.washLater) g_changed++; else g_skipped++;
    g_valueChange += r.after - r.before;
    if (notify && r.kind == game::Result::DONE) g_scoreIds.push_back(id);
    if (r.washLater) SetPending(id, (o.wash ? 1 : 0) | (o.body ? 2 : 0) | (o.repair ? 4 : 0));
    SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
    SetTimer(g_wnd, TM_STEP, 400, nullptr);                   // give the game some air between two vehicles
}

// ---------------------------------------------------------------- Regular check: current vehicle, odometer, garage cars
static void Poll() {
    DWORD now = GetTickCount();
    if (g_busy || (int)(now - g_nextPoll) < 0) return;
    game::PollIn in; in.odometer = IsOn(hOdo); for (auto& p : g_pending) in.pending.push_back(p.first);
    game::PollOut r;
    if (!RunOnMain([&] { r = game::Poll(in); }, 500) || !r.ok) { g_nextPoll = GetTickCount() + 5000; return; }   // main menu or loading: check less often
    bool sitting = !r.current.empty();
    if (sitting && r.current != g_lastId) {
        g_lastId = r.current; IniSet(L"LastVehicle", g_lastId);
        if (NameById(g_lastId).empty()) Refresh(true);        // bought since the last refresh
    }
    g_sitting = sitting; ShowCurrent();
    if (r.odometerActive != g_odoActive) { g_odoActive = r.odometerActive; if (g_odoActive) { Status(T(L"Odometer: rollback without wear is active.")); Log("odometer: wear disabled"); } }
    for (auto& p : g_pending) if (std::find(r.onMap.begin(), r.onMap.end(), p.first) == r.onMap.end()) p.second.seen = 0;
    for (auto& id : r.onMap) {
        Pending& p = g_pending[id];
        if (!p.seen) { p.seen = now | 1; continue; }
        if (now - p.seen < 8000) continue;                    // let the game finish restoring the vehicle first
        game::Options o; o.wash = p.flags & 1; o.body = p.flags & 2; o.repair = p.flags & 4; o.plates = false;
        game::Result res;
        Log("after garage [%s]", game::A(id).c_str());
        if (RunOnMain([&] { res = game::Improve(id, o); }) && res.kind != game::Result::LOCKED) {
            SetPending(id, 0); g_result[id] = ResultText(res); Refresh(true);
            Status(T(L"Washed after leaving the garage: ") + NameById(id)); SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
        }
        break;                                                // one vehicle per check; g_pending may have changed
    }
}

static void RunDiagnostics() {
    std::wstring p = std::wstring(g_api->dir) + L"CDTrainer-Diagnostics.txt";
    FILE* f = _wfopen(p.c_str(), L"w"); if (!f) { Status(T(L"The diagnostics file cannot be written.")); return; }
    fprintf(f, "Car Dealer Trainer %ls\n", VERSION);
    bool ok = RunOnMain([&] { game::Diagnose(f); }, 30000);
    fclose(f);
    Status(T(ok ? L"Diagnostics saved: CDTrainer-Diagnostics.txt (in the trainer folder)" : L"The game is not responding right now (loading?). Try again in a moment."));
}

static void SaveSettings() {
    IniSet(L"Wash", std::to_wstring(IsOn(hWash))); IniSet(L"Body", std::to_wstring(IsOn(hBody))); IniSet(L"Repair", std::to_wstring(IsOn(hRepair)));
    IniSet(L"Plates", std::to_wstring(IsOn(hPlates))); IniSet(L"UnlimitedOdometer", std::to_wstring(IsOn(hOdo)));
}

static void CreateControls() {
    hList = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP, 10, 10, 1220, 380, ID_LIST, WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    static const int widths[COLUMNS] = {190, 56, 74, 62, 52, 74, 62, 66, 54, 66, 76, 86, 276};
    for (int i = 0; i < COLUMNS; i++) { LVCOLUMNW c{}; c.mask = LVCF_WIDTH; c.cx = widths[i]; ListView_InsertColumn(hList, i, &c); }

    TCtl(L"BUTTON", L"What should be done?", BS_GROUPBOX, 10, 398, 600, 100, 0);
    hWash = TCtl(L"BUTTON", L"Wash and polish", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 420, 250, 20, ID_CHECK);
    hBody = TCtl(L"BUTTON", L"Bodywork and rust", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 444, 250, 20, ID_CHECK);
    hKm = TCtl(L"BUTTON", L"Set mileage to 0", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 468, 250, 20, 0);
    hRepair = TCtl(L"BUTTON", L"Repair (parts, fluids, tires)", BS_AUTOCHECKBOX | WS_TABSTOP, 284, 420, 316, 20, ID_CHECK);
    hPlates = TCtl(L"BUTTON", L"Replace license plates", BS_AUTOCHECKBOX | WS_TABSTOP, 284, 444, 316, 20, ID_CHECK);

    TCtl(L"BUTTON", L"Parts", BS_GROUPBOX, 620, 398, 610, 100, 0);
    hParts = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 634, 422, 240, 200, ID_PARTS);
    TCtl(L"BUTTON", L"Parts only: ticked", BS_PUSHBUTTON | WS_TABSTOP, 886, 420, 160, 28, ID_PSEL);
    TCtl(L"BUTTON", L"Parts only: all", BS_PUSHBUTTON | WS_TABSTOP, 1054, 420, 160, 28, ID_PALL);
    TCtl(L"STATIC", L"Also applies to the 100 % buttons. Replaced parts are not returned to storage.", SS_LEFT, 634, 464, 586, 20, 0);

    TCtl(L"BUTTON", L"Ticked to 100 %", BS_DEFPUSHBUTTON | WS_TABSTOP, 10, 508, 170, 34, ID_SEL);
    TCtl(L"BUTTON", L"All to 100 %", BS_PUSHBUTTON | WS_TABSTOP, 188, 508, 150, 34, ID_ALL);
    TCtl(L"BUTTON", L"Current/last vehicle to 100 %", BS_PUSHBUTTON | WS_TABSTOP, 346, 508, 264, 34, ID_CURRENT);
    TCtl(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP | WS_DISABLED, 618, 508, 100, 34, ID_CANCEL_JOB);
    hBar = Ctl(PROGRESS_CLASSW, L"", 0, 726, 517, 166, 16, 0); ShowWindow(hBar, SW_HIDE);
    TCtl(L"BUTTON", L"Refresh", BS_PUSHBUTTON | WS_TABSTOP, 900, 508, 110, 34, ID_REFRESH);
    TCtl(L"BUTTON", L"Diagnostics", BS_PUSHBUTTON | WS_TABSTOP, 1016, 508, 104, 34, ID_DIAG);
    TCtl(L"BUTTON", L"Reload", BS_PUSHBUTTON | WS_TABSTOP, 1126, 508, 104, 34, ID_RELOAD);

    hOdo = TCtl(L"BUTTON", L"Unlimited odometer rollback (needle stays at zero)", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 552, 400, 20, ID_ODO);
    hCurrent = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 430, 554, 470, 20, 0);
    TCtl(L"STATIC", L"Language:", SS_RIGHT, 980, 554, 90, 20, 0);
    hLang = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 1080, 550, 150, 200, ID_LANG);
    hStatus = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 12, 582, 1216, 20, 0);

    const struct { HWND h; const wchar_t* key; int def; } boxes[] = {{hWash, L"Wash", 1}, {hBody, L"Body", 1}, {hRepair, L"Repair", 1}, {hPlates, L"Plates", 1}, {hOdo, L"UnlimitedOdometer", 0}};
    for (auto& b : boxes) SendMessageW(b.h, BM_SETCHECK, IniInt(b.key, b.def) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)L"");
    std::wstring lang = IniStr(L"Language"); int sel = 0;
    for (int i = 0; i < LANG_COUNT; i++) { SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)LANGS[i].name); if (lang == LANGS[i].code) sel = i + 1; }
    SendMessageW(hLang, CB_SETCURSEL, sel, 0);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE:
        g_wnd = h; CreateControls();
        SetTimer(h, TM_AFTER, 100, nullptr); SetTimer(h, TM_POLL, 300, nullptr);
        return 0;
    case WM_TIMER:
        if (wp == TM_STEP) Step();
        else if (wp == TM_POLL) { if (!g_first) Poll(); }
        else if (wp == TM_AFTER) {
            KillTimer(h, TM_AFTER);
            if (g_busy) return 0;
            if (g_first) { ApplyLanguage(); Status(T(L"Reading vehicles \u2026")); g_first = false; Refresh(); return 0; }
            std::vector<std::wstring> ids; ids.swap(g_scoreIds);
            if (!ids.empty()) RunOnMain([&] { for (auto& i : ids) game::ScoreCheck(i, false); });
            Refresh(true);
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        if (n->hwndFrom != hList) break;
        if (n->code == LVN_ITEMCHANGING) {                    // locked vehicles cannot be ticked
            NMLISTVIEW* v = (NMLISTVIEW*)lp;
            if (!g_filling && (v->uChanged & LVIF_STATE) && ((v->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2 &&
                v->iItem >= 0 && v->iItem < (int)g_snap.cars.size() && g_snap.cars[v->iItem].lock != game::L_FREE) {
                Status(T(L"This vehicle is not touched: ") + StateText(g_snap.cars[v->iItem])); return TRUE; }
        }
        if (n->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)lp;
            if (d->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                size_t i = d->nmcd.dwItemSpec;
                if (i < g_snap.cars.size() && g_snap.cars[i].lock != game::L_FREE) d->clrText = RGB(140, 140, 140);
                return CDRF_DODEFAULT;
            }
        }
        break;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_REFRESH: g_result.clear(); Refresh(); break;
        case ID_DIAG: RunDiagnostics(); break;
        case ID_RELOAD: Status(T(L"Reloading mod \u2026")); g_api->RequestReload(); break;
        case ID_SEL: Start(TICKED, false); break;
        case ID_ALL: Start(ALL, false); break;
        case ID_CURRENT: Start(CURRENT, false); break;
        case ID_PSEL: Start(TICKED, true); break;
        case ID_PALL: Start(ALL, true); break;
        case ID_CANCEL_JOB: Finish(L"Cancelled"); break;
        case ID_CHECK: case ID_ODO: SaveSettings(); break;
        case ID_LANG:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int s = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
                IniSet(L"Language", s > 0 ? LANGS[s - 1].code : L"auto");
                ApplyLanguage(); Refresh();
            }
            break;
        }
        return 0;
    case WM_TRAINER_STOP: {
        RECT r; if (!IsIconic(h) && GetWindowRect(h, &r)) { g_api->winX = r.left; g_api->winY = r.top; }
        DestroyWindow(h); return 0;
    }
    case WM_CLOSE: ShowWindow(h, SW_MINIMIZE); return 0;      // starting CDTrainer.exe again brings it back
    case WM_DESTROY: for (int t : {TM_STEP, TM_AFTER, TM_POLL}) KillTimer(h, t); PostQuitMessage(0); return 0;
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
    RECT r{0, 0, 1240, 610}; AdjustWindowRect(&r, st, FALSE);
    HWND w = CreateWindowExW(WS_EX_TOPMOST, L"CDTrainerWnd", L"Car Dealer Trainer", st, g_api->winX, g_api->winY, r.right - r.left, r.bottom - r.top, nullptr, nullptr, g_self, nullptr);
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
    swprintf(g_iniPath, MAX_PATH + 32, L"%lsCDTrainer.ini", api->dir);
    g_lastId = IniStr(L"LastVehicle"); LoadPending();
    Log("Mod %ls started", VERSION);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready, 0, nullptr);
    WaitForSingleObject(ready, 10000);
    CloseHandle(ready);
    return g_uiThread != nullptr;
}
extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread) return true;
    PostMessageW(g_wnd, WM_TRAINER_STOP, 0, 0);
    if (WaitForSingleObject(g_uiThread, 30000) != WAIT_OBJECT_0) { Log("Mod does not respond, the old version stays in memory"); return false; }
    CloseHandle(g_uiThread); g_uiThread = nullptr; Log("Mod unloaded"); return true;
}
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = inst; DisableThreadLibraryCalls(inst); }
    return TRUE;
}
