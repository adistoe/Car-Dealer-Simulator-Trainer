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

static const wchar_t* VERSION = L"v0.15.0";
static LoaderApi* g_api;
static HINSTANCE g_self;
static HWND g_wnd, hList, hStatus, hBar, hParts, hLang, hCurrent, hZone, hTalk, hColor, hTick;
static HWND hWash, hBody, hRepair, hPlates, hFuel, hKm, hOdo, hPhoto, hEndless, hSoap, hAccel, hRep, hSpeed, hJump, hMoney, hBalance, hHold, hDeal[game::DEALS];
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
static int g_zone = -1;                                       // running teleport job: target area, otherwise -1
static int g_color = -1;                                      // running paint job: color, otherwise -1
static bool g_photo, g_repair, g_shooting;                              // running photo job; a vehicle is in the studio right now
static std::deque<std::pair<std::wstring, DWORD>> g_photos;   // vehicles to photograph and the earliest time, because the game updates the paint late
static int g_shots, g_noShots;
static DWORD g_live, g_resultAt;                              // time of the last automatic update / last finished job
static DWORD g_typed;                                         // last change of a number field
static int g_times[3] = {1, 1, 1};                            // reputation, walking speed, jump height in use
static double g_balance = -1;
static const double FACTORS[] = {1, 1.5, 2, 3, 5, 10, 0};      // negotiation range, see game.h
static std::vector<int> g_zones;                              // areas in the order of the drop-down list

static std::wstring g_lastId;                                 // vehicle the player sits in or sat in last
static bool g_sitting, g_odoActive;
struct Pending { int flags; DWORD seen; };                    // garage cars to finish outside; flags: 1 wash, 2 body, 4 repair
static std::map<std::wstring, Pending> g_pending;
static std::vector<std::wstring> g_scoreIds;                  // vehicles for the game's own rating notification
static DWORD g_nextPoll;
static std::vector<game::TimedOffer> g_deals;
static const wchar_t* DEAL_NAMES[game::DEALS] = {L"Dealer contract", L"B2B contract", L"Car fleet", L"Junkyard fleet", L"Pawn shop requests"};

static const UINT WM_TRAINER_STOP = WM_APP + 0x3B0;
enum { ID_LIST = 100, ID_REFRESH, ID_DIAG, ID_RELOAD, ID_SEL, ID_ALL, ID_TELEPORT, ID_ZONE, ID_PARTS, ID_CHECK, ID_CANCEL_JOB, ID_CURRENT, ID_LANG, ID_ODO, ID_TALK, ID_EXTRA, ID_MONEY, ID_SETMONEY, ID_TIMES, ID_STEP = ID_TIMES + 3, ID_HOLD = ID_STEP + 6, ID_DEAL, ID_COLOR = ID_DEAL + 3 * game::DEALS, ID_PAINT, ID_TICKALL };   // ID_STEP: minus and plus of each number field; ID_DEAL: less, more and new for each offer
enum { TM_STEP = 1, TM_AFTER, TM_POLL };
static const int COLUMNS = 17;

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

static bool InGarage(const std::wstring& id) { for (auto& c : g_snap.cars) if (c.id == id) return c.garage; return false; }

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
static std::wstring ZoneName(int z) {
    return T(z == game::ZONE_WAREHOUSE ? L"Warehouse parking" : z == game::ZONE_SIDE ? L"Side parking" : z == game::ZONE_FRONT ? L"Front parking"
             : z == game::ZONE_TUNING ? L"Tuning garage parking" : z == game::PLACE_TRANSPORTER ? L"Tow Transporter" : z == game::PLACE_GARAGE ? L"Underground garage" : L"My position (next to the driver's door)");
}
static std::wstring PlaceName(const game::Car& c) {           // empty if the vehicle is not on a known place
    static const wchar_t* zones[] = {L"photo studio", L"paint booth", L"car wash", L"body workshop", L"lift", L"air compressor", L"fuel dispenser"};
    int p = c.place;
    if (p < 0) return L"";
    if (p < 7) return T(zones[p]);
    if (p <= game::ZONE_TUNING) return ZoneName(p) + (c.spot.empty() ? L"" : L", " + T(L"no. {0}", {game::W(c.spot)}));
    return T(p == game::PLACE_GARAGE ? L"garage" : p == game::PLACE_LOADING ? L"loading space for the transporter" : p == game::PLACE_TRANSPORTER ? L"Tow Transporter"
             : p == game::PLACE_TOWTRUCK ? L"tow truck" : p == game::PLACE_TUNING ? L"tuning workshop" : L"parking space");
}
static std::wstring StateText(const game::Car& c) {
    std::wstring place = PlaceName(c), at = place.empty() ? L"" : L" \u00B7 " + place;
    if (c.lock == game::L_IN_USE && !place.empty()) return T(L"in use") + at;
    if (c.lock != game::L_FREE) return T(game::W(game::LockText(c.lock))) + at;
    auto res = g_result.find(c.id);
    if (res != g_result.end()) return res->second + at;
    if (c.garage) return T(L"garage \u2013 ready");
    if (!c.service && !place.empty()) return place + L" \u2013 " + T(L"ready");
    return T(c.service ? L"service vehicle \u2013 only when ticked" : L"ready") + at;
}
static void RowText(const game::Car& c, std::wstring (&cols)[COLUMNS]) {
    std::wstring kit = !c.slots ? L"?" : c.race == c.slots ? L"Race" : c.sport == c.slots ? L"Sport" : T(!c.race && !c.sport ? L"stock" : L"mixed");
    std::wstring plate = (c.state.empty() ? L"" : c.state + L", ") + T(c.plate ? L"new" : L"old");
    std::wstring t[COLUMNS] = {c.name, c.service ? L"\u2013" : T(c.type.c_str()), T(c.color.c_str()), plate, c.service ? L"\u2013" : c.id.substr(0, 6), std::to_wstring(c.year), c.dist < 0 ? L"\u2013" : Num(c.dist) + L" m", Pct(c.condition), Pct(c.paint), Pct(c.body), Pct(c.parts), kit,
                               Pct(c.fuel), Num(c.km), Num(c.value), Pct(c.rating), StateText(c)};
    for (int k = 0; k < COLUMNS; k++) cols[k].swap(t[k]);
}
// Shows g_snap. Rows are reused and only changed cells are written, so nothing flickers.
static void ShowTicks() {                                     // the check box in the table header: none, some or all
    int can = 0, on = 0, any = 0;
    for (int i = 0; i < ListView_GetItemCount(hList) && i < (int)g_snap.cars.size(); i++) {
        const game::Car& c = g_snap.cars[i]; bool t = ListView_GetCheckState(hList, i), all = c.lock == game::L_FREE && !c.service;
        any += t; can += all; on += all && t;
    }
    WPARAM s = !any ? BST_UNCHECKED : on == can ? BST_CHECKED : BST_INDETERMINATE;
    if ((WPARAM)SendMessageW(hTick, BM_GETCHECK, 0, 0) != s) SendMessageW(hTick, BM_SETCHECK, s, 0);
}
static void Fill(const std::set<std::wstring>& keep) {
    g_filling = true;
    int n = (int)g_snap.cars.size(), have = ListView_GetItemCount(hList);
    while (have > n) ListView_DeleteItem(hList, --have);
    for (int i = 0; i < n; i++) {
        const game::Car& c = g_snap.cars[i]; std::wstring cols[COLUMNS]; RowText(c, cols);
        if (i >= have) { LVITEMW it{}; it.mask = LVIF_TEXT; it.iItem = i; it.pszText = (wchar_t*)L""; ListView_InsertItem(hList, &it); }
        for (int k = 0; k < COLUMNS; k++) {
            wchar_t old[256] = L""; ListView_GetItemText(hList, i, k, old, 256);
            if (cols[k] != old) ListView_SetItemText(hList, i, k, (wchar_t*)cols[k].c_str());
        }
        BOOL on = c.lock == game::L_FREE && keep.count(c.id);
        if (!!ListView_GetCheckState(hList, i) != !!on) ListView_SetCheckState(hList, i, on);
        LPARAM lock = c.lock != game::L_FREE; LVITEMW it{}; it.mask = LVIF_PARAM; it.iItem = i; ListView_GetItem(hList, &it);
        if (it.lParam != lock) { it.lParam = lock; ListView_SetItem(hList, &it); ListView_RedrawItems(hList, i, i); }
    }
    g_filling = false; ShowTicks();
}
// Sorting by a column title: first click ascending, second descending, third back to the usual order (free vehicles first, nearest on top)
static int g_sort = -1; static bool g_sortDown;
static const wchar_t* const TITLES[COLUMNS] = {L"Vehicle", L"Type", L"Color", L"Plates", L"No.", L"Year", L"Distance", L"Condition", L"Paint", L"Body", L"Technical", L"Parts", L"Fuel", L"km", L"Value", L"Game rating", L"Status"};
static void SetHeaders() {
    for (int i = 0; i < COLUMNS; i++) {
        std::wstring t = (i ? L"" : L"       ") + std::wstring(i == g_sort ? g_sortDown ? L"\u2193 " : L"\u2191 " : L"") + T(TITLES[i]);
        LVCOLUMNW c{}; c.mask = LVCF_TEXT; c.pszText = (wchar_t*)t.c_str(); ListView_SetColumn(hList, i, &c);
    }
}
static void SortTable(std::vector<game::Car>& cars) {
    if (g_sort < 0) return;
    struct Key { double n; std::wstring s; int at; };
    std::vector<Key> keys;
    for (auto& c : cars) {
        std::wstring t[COLUMNS]; RowText(c, t); Key k{0, L"", (int)keys.size()};
        switch (g_sort) {
        case 5: k.n = c.year; break;       case 6: k.n = c.dist; break;    case 7: k.n = c.condition; break; case 8: k.n = c.paint; break;
        case 9: k.n = c.body; break;       case 10: k.n = c.parts; break;   case 12: k.n = c.fuel; break;     case 13: k.n = c.km; break;
        case 14: k.n = c.value; break;     case 15: k.n = c.rating; break;
        default: k.s = t[g_sort];
        }
        keys.push_back(k);
    }
    std::stable_sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) {
        if (g_sort == 6 && (a.n < 0) != (b.n < 0)) return b.n < 0;          // without a distance (garage): always at the end
        if (a.n != b.n) return g_sortDown ? a.n > b.n : a.n < b.n;
        int c = CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.s.c_str(), -1, b.s.c_str(), -1) - CSTR_EQUAL;
        return g_sortDown ? c > 0 : c < 0; });
    std::vector<game::Car> r; for (auto& k : keys) r.push_back(cars[k.at]);
    cars.swap(r);
}
static void FillZones() {
    if (SendMessageW(hZone, CB_GETDROPPEDSTATE, 0, 0)) return;
    static std::vector<std::wstring> shown; std::vector<std::wstring> names;
    int sel = (int)SendMessageW(hZone, CB_GETCURSEL, 0, 0), keep = sel >= 0 && sel < (int)g_zones.size() ? g_zones[sel] : IniInt(L"TeleportTarget", 0);
    std::vector<int> zones{game::ZONE_POSITION}; for (auto& a : g_snap.areas) zones.push_back(a.type);
    for (size_t i = 0; i < zones.size(); i++) {
        std::wstring n = ZoneName(zones[i]);
        if (i) { auto& a = g_snap.areas[i - 1]; n += L" \u2013 " + (a.total ? T(L"{0} of {1} free", {std::to_wstring(a.free), std::to_wstring(a.total)}) : T(a.type == game::PLACE_TRANSPORTER ? L"without trailer" : L"too far away")); }
        names.push_back(n);
    }
    if (names == shown && sel >= 0) return;
    shown = names; g_zones = zones; int now = 0;
    SendMessageW(hZone, CB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < zones.size(); i++) { SendMessageW(hZone, CB_ADDSTRING, 0, (LPARAM)names[i].c_str()); if (zones[i] == keep) now = (int)i; }
    SendMessageW(hZone, CB_SETCURSEL, now, 0);
}
static bool Refresh(bool quiet = false) {
    std::set<std::wstring> keep = Checked();
    game::Snapshot s;
    if (!RunOnMain([&] { s = game::TakeSnapshot(); })) { Status(T(L"The game is not responding right now (loading?). Try again in a moment.")); return false; }
    SortTable(s.cars); g_snap = s; g_live = GetTickCount();
    Fill(keep); FillZones(); ShowCurrent();
    if (!s.err.empty()) { Log("%s", s.err.c_str()); Status(T(game::W(s.err))); return false; }
    int free = 0, garage = 0;
    for (auto& c : g_snap.cars) if (c.lock == game::L_FREE) { free++; garage += c.garage; }
    if (!quiet) Status(T(L"{0} own vehicles, {1} of them editable ({2} in the garage).", {std::to_wstring(g_snap.cars.size()), std::to_wstring(free), std::to_wstring(garage)}) +
                       (s.dlc ? L"" : T(L" Sport and race parts are not available without the tuning DLC.")));
    return true;
}

// New data from the running game. The order stays as it is while the mouse is over the list.
static void LiveUpdate(game::Snapshot& s) {
    if (!s.err.empty()) return;
    std::set<std::wstring> keep = Checked();
    if (g_resultAt && GetTickCount() - g_resultAt > 60000) { g_result.clear(); g_resultAt = 0; }
    POINT p; RECT r; GetCursorPos(&p); GetWindowRect(hList, &r);
    if (PtInRect(&r, p) && GetForegroundWindow() == g_wnd) {
        std::map<std::wstring, int> at; for (size_t i = 0; i < g_snap.cars.size(); i++) at[g_snap.cars[i].id] = (int)i;
        auto pos = [&](const game::Car& c) { auto f = at.find(c.id); return f == at.end() ? 1 << 30 : f->second; };
        std::stable_sort(s.cars.begin(), s.cars.end(), [&](const game::Car& a, const game::Car& b) { return pos(a) < pos(b); });
    } else SortTable(s.cars);
    g_snap = s; Fill(keep); FillZones(); ShowCurrent();
}

static void SortBy(int column) {
    if (column < 0 || column >= COLUMNS) return;
    if (g_sort != column) { g_sort = column; g_sortDown = false; } else if (!g_sortDown) g_sortDown = true; else g_sort = -1;
    IniSet(L"SortBy", g_sort < 0 ? L"" : TITLES[g_sort]); IniSet(L"SortDown", std::to_wstring(g_sortDown));
    std::set<std::wstring> keep = Checked();
    if (g_sort < 0) game::SortCars(g_snap.cars); else SortTable(g_snap.cars);
    SetHeaders(); Fill(keep);
}
// All vehicles that can be edited, or none. The tow vehicles are left out here like everywhere else where "all" is meant.
static void TickAll(bool on) {
    std::set<std::wstring> keep; if (on) for (auto& c : g_snap.cars) if (c.lock == game::L_FREE && !c.service) keep.insert(c.id);
    Fill(keep); Status(T(L"{0} vehicles ticked.", {std::to_wstring(keep.size())}));
}

static void ShowBalance();
// ---------------------------------------------------------------- Language
static void ApplyLanguage() {
    int sel = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    std::wstring code;
    if (sel > 0) code = LANGS[sel - 1].code;
    else RunOnMain([&] { code = game::GameLanguage(); }, 5000);
    SelectLanguage(code);
    SetWindowTextW(g_wnd, (T(L"Car Dealer Simulator \u2013 Vehicle Trainer") + L" (" + VERSION + L")").c_str());
    for (auto& t : g_texts) SetWindowTextW(t.first, T(t.second).c_str());
    SetHeaders();
    RedrawWindow(hList, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    int p = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    SendMessageW(hParts, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Keep existing parts", L"Stock parts", L"Sport parts", L"Race parts"}) SendMessageW(hParts, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hParts, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"Parts", 0), 0), 3) : p, 0);
    p = (int)SendMessageW(hColor, CB_GETCURSEL, 0, 0); SendMessageW(hColor, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::COLOR_CHOICES; i++) SendMessageW(hColor, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(hColor, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"Color", 0), 0), game::COLOR_CHOICES - 1) : p, 0);
    SendMessageW(hLang, CB_RESETCONTENT, 0, 0);
    SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)T(L"As in game").c_str());
    for (auto& l : LANGS) SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)l.name);
    SendMessageW(hLang, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0); if (f < 0) f = std::min(std::max(IniInt(L"Negotiation", 0), 0), 6);
    SendMessageW(hTalk, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* x : {L"", L"1.5", L"2", L"3", L"5", L"10"}) SendMessageW(hTalk, CB_ADDSTRING, 0, (LPARAM)(*x ? T(L"Range \u00D7 {0}", {x}) : T(L"As in game")).c_str());
    SendMessageW(hTalk, CB_ADDSTRING, 0, (LPARAM)T(L"Every price is accepted").c_str());
    SendMessageW(hTalk, CB_SETCURSEL, f, 0);
    ShowBalance();
    g_result.clear();
}

// ---------------------------------------------------------------- Jobs
static void Busy(bool b) {
    g_busy = b;
    for (int id : {ID_DIAG, ID_RELOAD, ID_SEL, ID_ALL, ID_TELEPORT, ID_ZONE, ID_CURRENT, ID_LANG, ID_PAINT, ID_COLOR}) EnableWindow(GetDlgItem(g_wnd, id), !b);
    EnableWindow(hTick, !b);
    EnableWindow(GetDlgItem(g_wnd, ID_CANCEL_JOB), b);
    ShowWindow(hBar, b ? SW_SHOW : SW_HIDE);
}
enum Target { TICKED, ALL, CURRENT };
static void Start(Target target) {
    game::Options o; int mode = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    o.parts = mode < 0 ? 0 : mode;
    o.wash = IsOn(hWash); o.body = IsOn(hBody); o.repair = IsOn(hRepair); o.plates = IsOn(hPlates); o.fuel = IsOn(hFuel); o.mileage = IsOn(hKm);
    bool photo = IsOn(hPhoto), repair = o.wash || o.body || o.repair || o.plates || o.fuel || o.mileage || o.parts != game::PARTS_KEEP;
    std::set<std::wstring> sel = Checked();
    if (!Refresh(true)) return;
    if (!photo && !repair) { Status(T(L"Choose at least one thing to do.")); return; }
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
        if (photo) t += T(L"\nPhotos take about 10 seconds per vehicle and replace the old ones.");
        std::deque<std::wstring> q = g_queue; g_queue.clear(); g_busy = true;
        int a = MessageBoxW(g_wnd, t.c_str(), T(L"All vehicles").c_str(), MB_OKCANCEL | MB_ICONQUESTION);
        g_busy = false;
        if (a != IDOK) return;
        g_queue = q;
    }
    g_zone = g_color = -1; g_photo = photo; g_repair = repair; g_shooting = false; g_photos.clear(); g_shots = g_noShots = 0; g_opt = o; g_total = (int)g_queue.size(); g_changed = g_skipped = g_failed = 0; g_valueChange = 0; g_result.clear(); g_scoreIds.clear();
    Log("Start: %d vehicles, photos %d, parts mode %d, wash %d body %d repair %d plates %d fuel %d mileage %d", g_total, photo, o.parts, o.wash, o.body, o.repair, o.plates, o.fuel, o.mileage);
    SendMessageW(hBar, PBM_SETRANGE32, 0, g_total * (1 + photo)); SendMessageW(hBar, PBM_SETPOS, 0, 0);
    Busy(true); KillTimer(g_wnd, TM_AFTER); SetTimer(g_wnd, TM_STEP, 50, nullptr);
}
static void StartTeleport() {
    int i = (int)SendMessageW(hZone, CB_GETCURSEL, 0, 0), zone = i >= 0 && i < (int)g_zones.size() ? g_zones[i] : 0;
    std::set<std::wstring> sel = Checked();
    if (!Refresh(true)) return;
    g_queue.clear();
    for (auto& c : g_snap.cars) if (c.lock == game::L_FREE && sel.count(c.id)) g_queue.push_back(c.id);
    if (g_queue.empty()) { Status(T(L"Tick at least one vehicle on the left.")); return; }
    if (zone == game::ZONE_POSITION && g_queue.size() > 1) { g_queue.clear(); Status(T(L"Only one vehicle fits at your position. Tick just one.")); return; }
    g_zone = zone; g_color = -1; g_photo = false; g_photos.clear(); g_total = (int)g_queue.size(); g_changed = g_skipped = g_failed = 0; g_result.clear(); g_scoreIds.clear();
    Log("Teleport: %d vehicles to area %d", g_total, zone);
    SendMessageW(hBar, PBM_SETRANGE32, 0, g_total); SendMessageW(hBar, PBM_SETPOS, 0, 0);
    Busy(true); KillTimer(g_wnd, TM_AFTER); SetTimer(g_wnd, TM_STEP, 50, nullptr);
}
static void StartPaint() {
    int color = (int)SendMessageW(hColor, CB_GETCURSEL, 0, 0); if (color < 0) return;
    std::set<std::wstring> sel = Checked();
    if (!Refresh(true)) return;
    g_queue.clear();
    for (auto& c : g_snap.cars) if (c.lock == game::L_FREE && sel.count(c.id)) g_queue.push_back(c.id);
    if (g_queue.empty()) { Status(T(L"Tick at least one vehicle on the left.")); return; }
    g_color = color; g_zone = -1; g_photo = g_repair = false; g_photos.clear(); g_total = (int)g_queue.size(); g_changed = g_skipped = g_failed = 0; g_result.clear(); g_scoreIds.clear();
    Log("Paint: %d vehicles, color %d", g_total, color);
    SendMessageW(hBar, PBM_SETRANGE32, 0, g_total); SendMessageW(hBar, PBM_SETPOS, 0, 0);
    Busy(true); KillTimer(g_wnd, TM_AFTER); SetTimer(g_wnd, TM_STEP, 50, nullptr);
}
static std::wstring FirstProblem(const wchar_t* prefix) {
    std::wstring p = T(prefix); for (auto& r : g_result) if (size_t at = r.second.find(p); at != r.second.npos) { std::wstring s = L" " + NameById(r.first) + L": " + r.second.substr(at + p.size()); return s.back() == L'.' ? s : s + L"."; }
    return L"";
}
static void Finish(const wchar_t* head) {
    if (g_photo && g_shooting) { g_queue.clear(); g_photos.clear(); Status(T(L"Cancelled. The current pictures are finished first \u2026")); return; }
    g_resultAt = GetTickCount() | 1;
    KillTimer(g_wnd, TM_STEP); g_queue.clear(); Busy(false);
    Refresh(true);
    std::wstring shots = g_photo ? L" " + T(L"Photos: {0} vehicles, {1} not.", {std::to_wstring(g_shots), std::to_wstring(g_noShots)}) + (g_noShots ? FirstProblem(L"no photos: ") : L"") : L"";
    bool repaired = g_repair; g_photo = false; g_photos.clear();
    if (g_color >= 0) {
        Status(T(L"{0}: {1} vehicles painted {2}, {3} already had this color, {4} not possible.", {T(head), std::to_wstring(g_changed), T(game::COLORS[g_color].name), std::to_wstring(g_skipped), std::to_wstring(g_failed)}) + FirstProblem(L"not painted: "));
        g_color = -1; SetTimer(g_wnd, TM_AFTER, 3000, nullptr); return;
    }
    if (g_zone < 0 && !repaired) { Status(T(head) + L"." + shots); SetTimer(g_wnd, TM_AFTER, 3000, nullptr); return; }
    if (g_zone >= 0) {
        Status(T(L"{0}: {1} vehicles teleported, {2} not moved.", {T(head), std::to_wstring(g_changed), std::to_wstring(g_failed + g_skipped)}) + FirstProblem(L"not moved: "));
        g_zone = -1; SetTimer(g_wnd, TM_AFTER, 3000, nullptr); return;
    }
    Status(T(L"{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}.",
             {T(head), std::to_wstring(g_changed), std::to_wstring(g_skipped), std::to_wstring(g_failed), Signed(g_valueChange)}) + (shots.empty() ? L" " + T(L"The game updates the paint after a few seconds.") : shots));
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
    static std::wstring shot;                                 // vehicle being photographed
    auto photoResult = [&](bool ok, const std::wstring& why) {
        (ok ? g_shots : g_noShots)++; g_shooting = false;
        std::wstring& text = g_result[shot]; text += (text.empty() ? L"" : L", ") + (ok ? T(L"photographed") : T(L"no photos: ") + why);
        SendMessageW(hBar, PBM_SETPOS, g_total + g_shots + g_noShots, 0); SetTimer(g_wnd, TM_STEP, 300, nullptr);
    };
    if (g_shooting) {
        game::PhotoState st = game::PHOTO_FAILED; std::string err;
        if (!RunOnMain([&] { st = game::PhotoStep(err); })) { SetTimer(g_wnd, TM_STEP, 1000, nullptr); return; }
        if (st == game::PHOTO_BUSY) SetTimer(g_wnd, TM_STEP, 250, nullptr); else photoResult(st == game::PHOTO_DONE, T(game::W(err)));
        return;
    }
    if (g_queue.empty() && !g_photos.empty()) {
        shot = g_photos.front().first; int wait = (int)(g_photos.front().second - GetTickCount());
        Status(T(L"Photographing {0} ({1} of {2}) \u2026", {NameById(shot), std::to_wstring(g_shots + g_noShots + 1), std::to_wstring(g_shots + g_noShots + (int)g_photos.size())}));
        if (wait > 0) { SetTimer(g_wnd, TM_STEP, std::min(wait, 1000), nullptr); return; }
        g_photos.pop_front(); Log("Photo %s [%s]", game::A(NameById(shot)).c_str(), game::A(shot).c_str());
        game::Result r;
        if (!RunOnMain([&] { r = game::PhotoBegin(shot); })) { g_noShots++; Finish(L"Cancelled, the game is not responding"); return; }
        if (r.kind == game::Result::DONE) { g_shooting = true; SetTimer(g_wnd, TM_STEP, 250, nullptr); }
        else photoResult(false, T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
        return;
    }
    if (g_queue.empty()) { Finish(L"Finished"); return; }
    if (!g_repair && g_photo) { for (auto& q : g_queue) g_photos.push_back({q, GetTickCount()}); g_queue.clear(); SetTimer(g_wnd, TM_STEP, 10, nullptr); return; }
    std::wstring id = g_queue.front(), name = NameById(id); g_queue.pop_front();
    Status(T(L"Working on {0} ({1} of {2}) \u2026", {name, std::to_wstring(g_total - g_queue.size()), std::to_wstring(g_total)}));
    Log("%s [%s]", game::A(name).c_str(), game::A(id).c_str());
    game::Result r;
    if (g_zone >= 0) {
        int zone = g_zone;
        if (!RunOnMain([&] { r = game::Teleport(id, zone); })) { g_failed++; Finish(L"Cancelled, the game is not responding"); return; }
        bool ok = r.kind == game::Result::DONE; (ok ? g_changed : g_failed)++;
        if (r.kind == game::Result::UNCHANGED) { g_failed--; g_skipped++; }
        g_result[id] = r.kind == game::Result::UNCHANGED ? T(L"already there") : ok ? T(L"teleported") : T(L"not moved: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0); SetTimer(g_wnd, TM_STEP, 700, nullptr);
        return;
    }
    if (g_color >= 0) {
        int color = g_color;
        if (!RunOnMain([&] { r = game::Repaint(id, color); })) { g_failed++; Finish(L"Cancelled, the game is not responding"); return; }
        (r.kind == game::Result::DONE ? g_changed : r.kind == game::Result::UNCHANGED ? g_skipped : g_failed)++;
        g_result[id] = r.kind == game::Result::DONE ? T(L"painted") : r.kind == game::Result::UNCHANGED ? T(L"already has this color") : T(L"not painted: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0); SetTimer(g_wnd, TM_STEP, 200, nullptr);
        return;
    }
    game::Options o = g_opt; bool notify = g_total <= 3;
    if (!RunOnMain([&] { if (notify) game::ScoreCheck(id, true); r = game::Improve(id, o); })) { g_failed++; Finish(L"Cancelled, the game is not responding"); return; }
    g_result[id] = ResultText(r);
    if (g_photo && r.kind != game::Result::LOCKED) g_photos.push_back({id, GetTickCount() + (r.kind == game::Result::UNCHANGED ? 0 : 8000)});
    if (r.kind == game::Result::PARTIAL || r.kind == game::Result::FAILED) { g_failed++; if (!r.err.empty()) Log("  %s", r.err.c_str()); }
    else if (r.kind == game::Result::DONE || r.washLater) g_changed++; else g_skipped++;
    g_valueChange += r.after - r.before;
    if (notify && r.kind == game::Result::DONE) g_scoreIds.push_back(id);
    if (NameById(id).size() && r.kind != game::Result::LOCKED && InGarage(id)) SetPending(id, (o.wash ? 1 : 0) | (o.body ? 2 : 0) | (o.repair ? 4 : 0));
    SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
    SetTimer(g_wnd, TM_STEP, 400, nullptr);                   // give the game some air between two vehicles
}

// ---------------------------------------------------------------- Regular check: current vehicle, odometer, garage cars
static int Times(HWND h) { wchar_t t[8] = L""; GetWindowTextW(h, t, 8); return std::min(std::max(_wtoi(t), 1), 99); }
static void ShowBalance() {
    SetWindowTextW(hBalance, (T(L"Balance: ") + (g_balance < 0 ? std::wstring(L"\u2013") : Num(g_balance))).c_str());
}
static void ChangeBalance() {
    wchar_t t[32] = L""; GetWindowTextW(hMoney, t, 32); double v = _wtof(t);
    if (!*t || v > 999999999) { Status(T(L"Enter an amount between 0 and 999'999'999.")); return; }
    if (MessageBoxW(g_wnd, T(L"Change the balance from {0} to {1}?", {g_balance < 0 ? L"?" : Num(g_balance), Num(v)}).c_str(), L"Car Dealer Trainer", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    std::string err; bool ok = false;
    if (!RunOnMain([&] { ok = game::SetMoney(v, err); })) { Status(T(L"The game is not responding right now (loading?). Try again in a moment.")); return; }
    Status(ok ? T(L"The balance is now {0}.", {Num(v)}) : T(game::W(err)));
}
static std::wstring DealText(const game::TimedOffer& d) {
    if (!d.found) return L"\u2013";
    if (!d.unlocked) return T(L"not unlocked");
    if (d.left <= 0) return T(L"about to change");
    int m = (int)(d.left / game::MINUTE); wchar_t t[32]; swprintf(t, 32, L"%d:%02d", m / 60 % 24, m % 60);
    return T(d.open ? L"{0} d {1} left" : L"new in {0} d {1}", {std::to_wstring(m / 1440), t});
}
static void ShowDeals() {
    for (size_t k = 0; k < g_deals.size(); k++) { std::wstring s = DealText(g_deals[k]); wchar_t old[80] = L""; GetWindowTextW(hDeal[k], old, 80); if (s != old) SetWindowTextW(hDeal[k], s.c_str()); }
}
static void ChangeDeal(int k, int what) {
    if (!what && k < (int)g_deals.size() && g_deals[k].open && !g_deals[k].busy &&
        MessageBoxW(g_wnd, T(L"{0}: replace the open offer with a new one now?", {T(DEAL_NAMES[k])}).c_str(), L"Car Dealer Trainer", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    std::string err; bool ok = false; std::vector<game::TimedOffer> d;
    if (!RunOnMain([&] { ok = game::ChangeDeal(k, what, err); game::World w; std::string e; if (game::FindWorld(w, e)) game::DealTick(w, false, d); })) { Status(T(L"The game is not responding right now (loading?). Try again in a moment.")); return; }
    if (!d.empty()) { g_deals = d; ShowDeals(); }
    if (!ok) Log("offer %d: %s", k, err.c_str());
    Status(T(DEAL_NAMES[k]) + L": " + (!ok ? T(game::W(err)) : (what ? L"" : T(L"new offer, ")) + (k < (int)g_deals.size() ? DealText(g_deals[k]) : L"")));
}
static void SaveSettings();
static void Poll() {
    DWORD now = GetTickCount();
    if (g_busy || (int)(now - g_nextPoll) < 0) return;
    game::PollIn in; in.odometer = IsOn(hOdo); for (auto& p : g_pending) in.pending.push_back(p.first);
    int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0); in.factor = f >= 0 && f < 7 ? FACTORS[f] : 1;
    if (now - g_typed > 600) { HWND h[3] = {hRep, hSpeed, hJump}; for (int i = 0; i < 3; i++) g_times[i] = Times(h[i]); if (g_typed) { g_typed = 0; SaveSettings(); } }        // not while a number is being typed
    in.extras.fuel = IsOn(hEndless); in.extras.wash = IsOn(hSoap); in.extras.accel = IsOn(hAccel);
    in.extras.reputation = g_times[0]; in.extras.speed = g_times[1]; in.extras.jump = g_times[2];
    in.hold = IsOn(hHold);
    in.live = !IsIconic(g_wnd) && now - g_live > 2000;
    game::PollOut r;
    if (!RunOnMain([&] { r = game::Poll(in); }, 500) || !r.ok) { g_nextPoll = GetTickCount() + 5000; return; }   // main menu or loading: check less often
    SetTimer(g_wnd, TM_POLL, r.talk.open ? 80 : 300, nullptr);
    if (r.money != g_balance) { g_balance = r.money; ShowBalance(); }
    g_deals = r.deals; ShowDeals();
    if (r.talk.accepted) Status(T(L"Negotiation: {0} is accepted.", {Num(r.talk.price)}));
    if (r.fresh) { g_live = GetTickCount(); LiveUpdate(r.snap); }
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
        if (now - p.seen < 10000) continue;                    // let the game finish restoring the vehicle first
        game::Options o; o.wash = p.flags & 1; o.body = p.flags & 2; o.repair = p.flags & 4; o.plates = o.fuel = false;
        game::Result res;
        Log("after garage [%s]", game::A(id).c_str());
        if (RunOnMain([&] { res = game::Improve(id, o); }) && res.kind != game::Result::LOCKED) {
            SetPending(id, 0); g_result[id] = ResultText(res); Refresh(true);
            if (res.kind == game::Result::DONE) Status(T(L"Finished after leaving the garage: ") + NameById(id));
            SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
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
    IniSet(L"Plates", std::to_wstring(IsOn(hPlates))); IniSet(L"Fuel", std::to_wstring(IsOn(hFuel))); IniSet(L"Photos", std::to_wstring(IsOn(hPhoto))); IniSet(L"Mileage", std::to_wstring(IsOn(hKm))); IniSet(L"UnlimitedOdometer", std::to_wstring(IsOn(hOdo)));
    IniSet(L"EndlessFuel", std::to_wstring(IsOn(hEndless))); IniSet(L"StrongWash", std::to_wstring(IsOn(hSoap))); IniSet(L"InstantAcceleration", std::to_wstring(IsOn(hAccel)));
    IniSet(L"HoldOffers", std::to_wstring(IsOn(hHold))); IniSet(L"ReputationTimes", std::to_wstring(Times(hRep))); IniSet(L"WalkSpeedTimes", std::to_wstring(Times(hSpeed))); IniSet(L"JumpHeightTimes", std::to_wstring(Times(hJump)));
}

// The check box is a child of the header, so it scrolls along with the table.
static LRESULT CALLBACK HeaderProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_COMMAND && (HWND)lp == hTick) { if (HIWORD(wp) == BN_CLICKED) SendMessageW(g_wnd, WM_COMMAND, wp, lp); return 0; }
    if (m == WM_SIZE) SetWindowPos(hTick, nullptr, 4, std::max(0, (HIWORD(lp) - 13) / 2), 13, 13, SWP_NOZORDER | SWP_NOACTIVATE);
    if (m == WM_NCDESTROY) RemoveWindowSubclass(h, HeaderProc, id);
    return DefSubclassProc(h, m, wp, lp);
}
static void CreateControls() {
    hList = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP, 10, 10, 1500, 380, ID_LIST, WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    static const int widths[COLUMNS] = {170, 82, 98, 106, 64, 58, 74, 66, 52, 74, 62, 56, 52, 62, 62, 84, 254};
    for (int i = 0; i < COLUMNS; i++) { LVCOLUMNW c{}; c.mask = LVCF_WIDTH | LVCF_TEXT; c.pszText = (wchar_t*)L" "; c.cx = widths[i]; ListView_InsertColumn(hList, i, &c); }
    HWND head = ListView_GetHeader(hList); SetWindowLongPtrW(head, GWL_STYLE, GetWindowLongPtrW(head, GWL_STYLE) | WS_CLIPCHILDREN);
    RECT hr; GetClientRect(head, &hr);
    hTick = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_3STATE, 4, std::max(0, (int)(hr.bottom - 13) / 2), 13, 13, head, (HMENU)(INT_PTR)ID_TICKALL, g_self, nullptr);
    SetWindowSubclass(head, HeaderProc, 1, 0);

    TCtl(L"BUTTON", L"What should be done?", BS_GROUPBOX, 10, 398, 740, 100, 0);
    hWash = TCtl(L"BUTTON", L"Wash and polish", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 420, 184, 20, ID_CHECK);
    hBody = TCtl(L"BUTTON", L"Bodywork and rust", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 444, 184, 20, ID_CHECK);
    hPlates = TCtl(L"BUTTON", L"Replace license plates", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 468, 184, 20, ID_CHECK);
    hRepair = TCtl(L"BUTTON", L"Repair (parts, exhaust, fluids, tires)", BS_AUTOCHECKBOX | WS_TABSTOP, 210, 420, 298, 20, ID_CHECK);
    hFuel = TCtl(L"BUTTON", L"Fill the tank", BS_AUTOCHECKBOX | WS_TABSTOP, 210, 444, 298, 20, ID_CHECK);
    hKm = TCtl(L"BUTTON", L"Set mileage to 0", BS_AUTOCHECKBOX | WS_TABSTOP, 210, 468, 298, 20, ID_CHECK);
    TCtl(L"STATIC", L"Parts:", SS_LEFT, 512, 422, 224, 18, 0);
    hParts = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 512, 439, 224, 200, ID_PARTS);
    hPhoto = TCtl(L"BUTTON", L"Take photos", BS_AUTOCHECKBOX | WS_TABSTOP, 512, 468, 224, 20, ID_CHECK);

    TCtl(L"BUTTON", L"Teleport", BS_GROUPBOX, 760, 398, 395, 100, 0);
    hZone = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 774, 422, 367, 240, ID_ZONE);
    TCtl(L"BUTTON", L"Teleport ticked", BS_PUSHBUTTON | WS_TABSTOP, 774, 456, 200, 30, ID_TELEPORT);
    TCtl(L"BUTTON", L"Change color", BS_GROUPBOX, 1165, 398, 345, 100, 0);
    hColor = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 1179, 422, 317, 480, ID_COLOR);
    TCtl(L"BUTTON", L"Paint ticked", BS_PUSHBUTTON | WS_TABSTOP, 1179, 456, 200, 30, ID_PAINT);

    TCtl(L"BUTTON", L"Repair ticked", BS_DEFPUSHBUTTON | WS_TABSTOP, 10, 508, 170, 34, ID_SEL);
    TCtl(L"BUTTON", L"Repair all", BS_PUSHBUTTON | WS_TABSTOP, 188, 508, 150, 34, ID_ALL);
    TCtl(L"BUTTON", L"Repair current/last vehicle", BS_PUSHBUTTON | WS_TABSTOP, 346, 508, 264, 34, ID_CURRENT);
    TCtl(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP | WS_DISABLED, 618, 508, 100, 34, ID_CANCEL_JOB);
    hBar = Ctl(PROGRESS_CLASSW, L"", 0, 726, 517, 446, 16, 0); ShowWindow(hBar, SW_HIDE);
    std::wstring by = IniStr(L"SortBy"); for (int i = 0; i < COLUMNS; i++) if (by == TITLES[i]) g_sort = i;
    g_sortDown = IniInt(L"SortDown", 0) != 0;
    TCtl(L"BUTTON", L"Diagnostics", BS_PUSHBUTTON | WS_TABSTOP, 1296, 508, 104, 34, ID_DIAG);
    TCtl(L"BUTTON", L"Reload", BS_PUSHBUTTON | WS_TABSTOP, 1406, 508, 104, 34, ID_RELOAD);

    hOdo = TCtl(L"BUTTON", L"Unlimited odometer rollback (needle stays at zero)", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 552, 400, 20, ID_ODO);
    hCurrent = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 430, 554, 750, 20, 0);
    TCtl(L"STATIC", L"Language:", SS_RIGHT, 1260, 554, 90, 20, 0);
    hLang = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 1360, 550, 150, 200, ID_LANG);
    hStatus = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 12, 808, 1496, 20, 0);
    TCtl(L"STATIC", L"Negotiations:", SS_LEFT, 12, 583, 116, 20, 0);
    hTalk = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 130, 579, 282, 240, ID_TALK);
    TCtl(L"STATIC", L"Applies to buying and selling, also online. The customer agrees within the chosen range.", SS_LEFT, 430, 583, 790, 20, 0);

    TCtl(L"BUTTON", L"Extras (switch the same option off in other mods)", BS_GROUPBOX, 10, 610, 1500, 90, 0);
    hEndless = TCtl(L"BUTTON", L"Endless fuel (vehicle you are driving)", BS_AUTOCHECKBOX | WS_TABSTOP, 24, 632, 290, 20, ID_EXTRA);
    hSoap = TCtl(L"BUTTON", L"Stronger washing, waxing and polishing", BS_AUTOCHECKBOX | WS_TABSTOP, 330, 632, 310, 20, ID_EXTRA);
    hAccel = TCtl(L"BUTTON", L"Full speed at once (on foot)", BS_AUTOCHECKBOX | WS_TABSTOP, 656, 632, 240, 20, ID_EXTRA);
    const struct { HWND* h; const wchar_t *text, *key; int x, w; } lists[] = {{&hRep, L"Reputation:", L"ReputationTimes", 24, 80}, {&hSpeed, L"Walking speed:", L"WalkSpeedTimes", 330, 100}, {&hJump, L"Jump height:", L"JumpHeightTimes", 656, 90}};
    for (auto& l : lists) {
        TCtl(L"STATIC", l.text, SS_LEFT, l.x, 666, l.w, 20, 0);
        int i = (int)(&l - lists), x = l.x + l.w + 4;
        TCtl(L"STATIC", L"\u00D7", SS_LEFT, x, 666, 12, 20, 0);
        Ctl(L"BUTTON", L"\u2212", BS_PUSHBUTTON | WS_TABSTOP, x + 14, 661, 28, 26, ID_STEP + i * 2);
        *l.h = Ctl(L"EDIT", L"", ES_NUMBER | ES_CENTER | WS_TABSTOP, x + 44, 662, 44, 24, ID_TIMES + i, WS_EX_CLIENTEDGE); SendMessageW(*l.h, EM_SETLIMITTEXT, 2, 0);
        Ctl(L"BUTTON", L"+", BS_PUSHBUTTON | WS_TABSTOP, x + 90, 661, 28, 26, ID_STEP + i * 2 + 1);
        SetWindowTextW(*l.h, std::to_wstring(std::min(std::max(IniInt(l.key, 1), 1), 99)).c_str());
    }
    TCtl(L"BUTTON", L"Contracts and offers: time left", BS_GROUPBOX, 10, 706, 1500, 92, 0);
    for (int k = 0; k < game::DEALS; k++) {
        int x = 24 + k % 3 * 500, y = 728 + k / 3 * 34, id = ID_DEAL + 3 * k;
        TCtl(L"STATIC", DEAL_NAMES[k], SS_LEFT, x, y + 4, 136, 20, 0);
        hDeal[k] = Ctl(L"STATIC", L"\u2013", SS_LEFT | SS_NOPREFIX, x + 138, y + 4, 134, 20, 0);
        TCtl(L"BUTTON", L"\u22121 day", BS_PUSHBUTTON | WS_TABSTOP, x + 274, y, 58, 26, id);
        TCtl(L"BUTTON", L"+1 day", BS_PUSHBUTTON | WS_TABSTOP, x + 334, y, 58, 26, id + 1);
        TCtl(L"BUTTON", L"New", BS_PUSHBUTTON | WS_TABSTOP, x + 394, y, 52, 26, id + 2);
    }
    hHold = TCtl(L"BUTTON", L"Hold the time (open offers do not run out)", BS_AUTOCHECKBOX | WS_TABSTOP, 1024, 766, 440, 20, ID_HOLD);
    hBalance = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 1200, 634, 296, 20, 0);
    hMoney = Ctl(L"EDIT", L"", ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, 1200, 662, 130, 24, ID_MONEY, WS_EX_CLIENTEDGE); SendMessageW(hMoney, EM_SETLIMITTEXT, 9, 0);
    SetWindowTextW(hMoney, IniStr(L"Amount").c_str());
    TCtl(L"BUTTON", L"Set balance", BS_PUSHBUTTON | WS_TABSTOP, 1338, 660, 158, 28, ID_SETMONEY);

    const struct { HWND h; const wchar_t* key; int def; } boxes[] = {{hWash, L"Wash", 1}, {hBody, L"Body", 1}, {hRepair, L"Repair", 1}, {hPlates, L"Plates", 1}, {hFuel, L"Fuel", 1}, {hPhoto, L"Photos", 0}, {hKm, L"Mileage", 0}, {hOdo, L"UnlimitedOdometer", 0}, {hEndless, L"EndlessFuel", 0}, {hSoap, L"StrongWash", 0}, {hAccel, L"InstantAcceleration", 0}, {hHold, L"HoldOffers", 0}};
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
        if (n->code == LVN_ITEMCHANGED && !g_filling && (((NMLISTVIEW*)lp)->uChanged & LVIF_STATE)) ShowTicks();
        if (n->code == LVN_COLUMNCLICK) { if (!g_busy) SortBy(((NMLISTVIEW*)lp)->iSubItem); return 0; }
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
        case ID_SEL: Start(TICKED); break;
        case ID_ALL: Start(ALL); break;
        case ID_CURRENT: Start(CURRENT); break;
        case ID_TELEPORT: StartTeleport(); break;
        case ID_PAINT: StartPaint(); break;
        case ID_TICKALL: if (!g_busy) TickAll(SendMessageW(hTick, BM_GETCHECK, 0, 0) != BST_CHECKED); break;
        case ID_COLOR: if (HIWORD(wp) == CBN_SELCHANGE) IniSet(L"Color", std::to_wstring(SendMessageW(hColor, CB_GETCURSEL, 0, 0))); break;
        case ID_TALK:
            if (HIWORD(wp) == CBN_SELCHANGE) IniSet(L"Negotiation", std::to_wstring(SendMessageW(hTalk, CB_GETCURSEL, 0, 0)));
            break;
        case ID_ZONE:
            if (HIWORD(wp) == CBN_SELCHANGE) { int i = (int)SendMessageW(hZone, CB_GETCURSEL, 0, 0); if (i >= 0 && i < (int)g_zones.size()) IniSet(L"TeleportTarget", std::to_wstring(g_zones[i])); }
            break;
        case ID_CANCEL_JOB: Finish(L"Cancelled"); break;
        case ID_CHECK: case ID_ODO: case ID_HOLD: SaveSettings(); break;
        case ID_EXTRA: if (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == CBN_SELCHANGE) SaveSettings(); break;
        case ID_TIMES: case ID_TIMES + 1: case ID_TIMES + 2:
            g_typed = GetTickCount();
            if (HIWORD(wp) == EN_KILLFOCUS) {                 // an empty field or 0 becomes 1
                HWND e = (HWND)lp; wchar_t t[8] = L""; GetWindowTextW(e, t, 8); std::wstring v = std::to_wstring(Times(e)); if (v != t) SetWindowTextW(e, v.c_str());
                SaveSettings();
            }
            break;
        case ID_STEP: case ID_STEP + 1: case ID_STEP + 2: case ID_STEP + 3: case ID_STEP + 4: case ID_STEP + 5: {
            int k = LOWORD(wp) - ID_STEP; HWND e = GetDlgItem(h, ID_TIMES + k / 2);
            SetWindowTextW(e, std::to_wstring(std::min(std::max(Times(e) + (k % 2 ? 1 : -1), 1), 99)).c_str()); SaveSettings();
            break;
        }
        case ID_PARTS:
            if (HIWORD(wp) == CBN_SELCHANGE) IniSet(L"Parts", std::to_wstring(SendMessageW(hParts, CB_GETCURSEL, 0, 0)));
            break;
        case ID_MONEY:
            if (HIWORD(wp) == EN_KILLFOCUS) { wchar_t t[32] = L""; GetWindowTextW(hMoney, t, 32); IniSet(L"Amount", t); }
            break;
        case ID_SETMONEY: ChangeBalance(); break;
        case ID_DEAL ... ID_DEAL + 3 * game::DEALS - 1: { int k = LOWORD(wp) - ID_DEAL; ChangeDeal(k / 3, k % 3 == 0 ? -1 : k % 3 == 1 ? 1 : 0); break; }
        case IDOK: if (GetFocus() == hMoney) ChangeBalance(); break;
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
        SaveSettings();
        if (g_shooting) RunOnMain([] { game::PhotoAbort(); }, 2000);
        RunOnMain([] { game::ExtrasOff(); }, 2000);
        RECT r; if (!IsIconic(h) && GetWindowRect(h, &r)) { g_api->winX = r.left; g_api->winY = r.top; }
        DestroyWindow(h); return 0;
    }
    case WM_EXITSIZEMOVE: {                                   // the window was moved
        RECT r; if (!IsIconic(h) && GetWindowRect(h, &r)) { IniSet(L"WindowX", std::to_wstring(r.left)); IniSet(L"WindowY", std::to_wstring(r.top)); }
        return 0;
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
    RECT r{0, 0, 1520, 836}; AdjustWindowRect(&r, st, FALSE);
    if (!IniStr(L"WindowX").empty()) {                        // last position, unless that screen is gone
        int x = IniInt(L"WindowX", 80), y = IniInt(L"WindowY", 80); RECT bar{x, y, x + (r.right - r.left), y + 40};
        if (MonitorFromRect(&bar, MONITOR_DEFAULTTONULL)) { g_api->winX = x; g_api->winY = y; }
    }
    {                                                         // keep the whole window on the screen
        int cw = r.right - r.left, ch = r.bottom - r.top; RECT at{g_api->winX, g_api->winY, g_api->winX + cw, g_api->winY + ch};
        MONITORINFO mi{}; mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromRect(&at, MONITOR_DEFAULTTONEAREST), &mi)) {
            g_api->winX = std::max((int)mi.rcWork.left, std::min((int)g_api->winX, (int)mi.rcWork.right - cw));
            g_api->winY = std::max((int)mi.rcWork.top, std::min((int)g_api->winY, (int)mi.rcWork.bottom - ch));
        }
    }
    HWND w = CreateWindowExW(0, L"CDTrainerWnd", L"Car Dealer Trainer", st, g_api->winX, g_api->winY, r.right - r.left, r.bottom - r.top, nullptr, nullptr, g_self, nullptr);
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
