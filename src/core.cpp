// CDSTrainerCore.dll - the mod window. Runs inside the game; the loader attaches and detaches it.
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

static const wchar_t* VERSION = L"v1.0.0";
static LoaderApi* g_api;
static HINSTANCE g_self;
static HWND g_wnd, hList, hStatus, hBar, hParts, hLang, hZone, hTalk, hColor, hTick;
static HWND hWash, hBody, hRepair, hPlates, hFuel, hKm, hOdo, hPhoto, hEndless, hSoap, hAccel, hRep, hSpeed, hJump,
    hCrowd, hTrip, hMoney, hBalance, hHold, hTablet, hDeal[game::DEALS];
static HFONT g_font;
// Look: Windows 11 colors; sizes in pixels at 100 % display scaling, see S()
static int g_dpi = 96;

static int S(int v) {
    return MulDiv(v, g_dpi, 96);
}

static const COLORREF C_BG = RGB(243, 244, 246), C_CARD = RGB(255, 255, 255), C_LINE = RGB(223, 226, 231),
                      C_TEXT = RGB(31, 35, 40), C_MUTED = RGB(98, 106, 116), C_ACCENT = RGB(0, 103, 192),
                      C_ACCENT_DOWN = RGB(0, 78, 148), C_ACCENT_HOT = RGB(26, 124, 212), C_HOT = RGB(236, 243, 251),
                      C_DOWN = RGB(217, 230, 244), C_ROW = RGB(248, 249, 251), C_SALE = RGB(38, 98, 150),
                      C_NEW = RGB(20, 125, 60), C_OWN = RGB(165, 95, 0), C_LOCKED = RGB(150, 155, 162),
                      C_WAIT = RGB(112, 80, 190),  // vehicles in the table
    C_FULL = RGB(190, 40, 40);
static HBRUSH g_bgBrush, g_cardBrush;
static HFONT g_fontBold, g_fontSec, g_fontTitle;
static HWND g_content, g_bar, hTitle, hSub, hLangLabel, hListTitle, hCount, hCancel, hScope[3], hSec[8], hScopeLabel,
    hHeadRepair, hHeadTele, hHeadPaint, hPartsLabel, hZoneLabel, hColorLabel, hColorNote, hTalkLabel, hTalkHint,
    hExtraHint, hDealName[game::DEALS], hTimesLabel[5], hTimesX[5];
static std::vector<HWND> g_secCtl[8];   // controls of each section, hidden while it is folded
static std::set<HWND> g_onBg, g_muted;  // texts on the window background / in grey
static bool g_open[8] = {true, true, true, true, true, true, true, true};
static int g_scope, g_scroll, g_contentH;  // which vehicles the actions use: ticked, all, current/last

// White area; head: height of its title row; lines: dividers
struct Card {
    RECT r;
    int head;
    std::vector<int> lines;
};

static std::vector<Card> g_cards;
static BOOL(WINAPI* pSetWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);
static BOOL(WINAPI* pRemoveWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR);
static LRESULT(WINAPI* pDefSubclassProc)(HWND, UINT, WPARAM, LPARAM);
static HRESULT(WINAPI* pSetWindowTheme)(HWND, LPCWSTR, LPCWSTR);
static HANDLE g_uiThread;
static wchar_t g_logPath[MAX_PATH + 32], g_iniPath[MAX_PATH + 32];
static game::Snapshot g_snap;
static std::vector<int> g_rows;               // vehicle of each table row; the search hides the others
static std::set<std::wstring> g_hiddenTicks;  // ticks of vehicles that the search or the filter hides; they come back
                                              // with them, but nothing is done to them
static HWND hSearch, hRange, hRangeLabel, hSaleHint, hFixed, hLeasing, hOnline, hWarranty, hSalePark, hSalePhotos,
    hPrice, hLimit, hLimitLabel, hLimitUnit, hBuying, hSelling;
static HWND hBrand, hModel, hNewColor, hNewZone, hSpawnHint, hBrandLabel, hModelLabel, hNewColorLabel, hNewZoneLabel;
// Vehicles for sale can be ticked too, but only for changing or removing their ads; everything else still leaves them
// alone.
// Vehicles the running job still has to do / ticks that come back after it
static std::set<std::wstring> g_job, g_jobTicks;

// For sale or waiting for a space
static bool HasAd(const game::Car& c) {
    return c.lock == game::L_FOR_SALE || c.lock == game::L_WAITING;
}

// The running job uses it only for a moment
static bool Editable(const game::Car& c) {
    return c.lock == game::L_FREE || (c.lock == game::L_IN_USE && g_job.count(c.id));
}

static bool Tickable(const game::Car& c) {
    return Editable(c) || HasAd(c);
}

// Jobs started while another one is running are lined up and run one after another, before the sale queue.
struct Job {
    int n = 0;
    std::vector<std::wstring> ids;
    int zone = -1, color = -1;
    bool photo = false, repair = false;
    game::Options opt;
    bool sale = false, automatic = false, park = false, photos = false;
    int mode = 0;
    game::SaleOptions ad;  // automatic: from the sale queue
    int spawn = 0, model = 0, newColor = 0, newZone = 0;
};

static Job g_now;
static std::deque<Job> g_plans;
static int g_planNo;                             // the running job, the ones after it
static std::map<std::wstring, DWORD> g_painted;  // when a job changed the paint; the game shows it a little later

static int PaintWait(const std::wstring& id) {
    auto f = g_painted.find(id);
    if (f == g_painted.end())
        return 0;
    int left = 3000 - (int)(GetTickCount() - f->second);
    if (left <= 0)
        g_painted.erase(f);
    return std::max(left, 0);
}

static std::deque<std::wstring> g_queue;
static game::Options g_opt;
static int g_total, g_changed, g_skipped, g_failed;
static double g_valueChange;
static std::wstring g_autoText;  // result of the job for one vehicle from the sale queue
static std::map<std::wstring, std::wstring> g_result;
static bool g_filling, g_busy, g_first = true;
static int g_zone = -1;   // running teleport job: target area, otherwise -1
static int g_color = -1;  // running paint job: color, otherwise -1
static bool g_closing;    // close the window as soon as the photo studio is done

enum SaleMode { SALE_NEW, SALE_EDIT, SALE_REMOVE };

static int g_saleMode;
static bool g_saleAuto, g_salePark, g_salePhotos;
static int g_queued;  // the running sales job comes from the queue; its options; vehicles it added to the queue
// g_saleFirst: photos before parking; running sales job; what was already done for the current vehicle
static bool g_sale, g_saleShot, g_saleFirst, g_saleParked, g_saleStop;
static std::wstring g_saleId;
static game::SaleOptions g_saleOpt;
static DWORD g_saleSince;
static int g_spawn;  // running spawn job: 1 looking for a place, 2 waiting for the paint
static std::wstring g_spawnId;
static int g_spawnModel, g_spawnColor, g_spawnZone;
static std::vector<int> g_newZones;
static bool g_areaReady;                    // the destination of a teleport is loaded
static bool g_photo, g_repair, g_shooting;  // running photo job; a vehicle is in the studio right now
// Vehicles to photograph and the earliest time, because the game updates the paint late
static std::deque<std::pair<std::wstring, DWORD>> g_photos;
static int g_shots, g_noShots;
static DWORD g_live, g_resultAt;          // time of the last automatic update / last finished job
static DWORD g_typed;                     // last change of a number field
static int g_times[5] = {1, 1, 1, 1, 1};  // reputation, walking speed, jump height, customers, tow transporter in use
static double g_balance = -1;
static const double FACTORS[] = {1, 1.5, 2, 3, 5, 10, 0};  // negotiation range, see game.h
static std::vector<int> g_zones;                           // areas in the order of the drop-down list

static std::wstring g_lastId;  // vehicle the player sits in or sat in last
static bool g_sitting, g_odoActive;

// Garage cars to finish outside; flags: 1 wash, 2 body, 4 repair
struct Pending {
    int flags;
    DWORD seen;
};

static std::map<std::wstring, Pending> g_pending;
static std::vector<std::wstring> g_scoreIds;  // vehicles for the game's own rating notification
static DWORD g_nextPoll;
static std::vector<game::TimedOffer> g_deals;
static const wchar_t* DEAL_NAMES[game::DEALS] = {L"Dealer contract", L"B2B contract", L"Car fleet", L"Junkyard fleet",
                                                 L"Pawn shop requests"};

static const UINT WM_TRAINER_STOP = WM_APP + 0x3B0;

// ID_STEP: minus and plus of each number field; ID_DEAL: less, more and new for each offer
enum {
    ID_SPAWN = 60,
    ID_BRAND,
    ID_MODEL,
    ID_NEWCOLOR,
    ID_NEWZONE,
    ID_LIST = 100,
    ID_REFRESH,
    ID_DIAG,
    ID_RELOAD,
    ID_SEL,
    ID_ALL,
    ID_TELEPORT,
    ID_ZONE,
    ID_PARTS,
    ID_CHECK,
    ID_CANCEL_JOB,
    ID_CURRENT,
    ID_LANG,
    ID_ODO,
    ID_HAGGLE,
    ID_TALK,
    ID_EXTRA,
    ID_MONEY,
    ID_SETMONEY,
    ID_TIMES,
    ID_STEP = ID_TIMES + 5,
    ID_HOLD = ID_STEP + 10,
    ID_DEAL,
    ID_COLOR = ID_DEAL + 3 * game::DEALS,
    ID_PAINT,
    ID_TICKALL,
    ID_SCOPE,
    ID_SECTION = ID_SCOPE + 3,
    ID_RESET = ID_SECTION + 8,
    ID_SEARCH,
    ID_CLEAR,
    ID_SALE,
    ID_SALEOPT,
    ID_RANGE,
    ID_EDITAD,
    ID_OFFSALE,
    ID_LOADAD,
    ID_PRICE,
    ID_WORN,
    ID_LIMIT,
    ID_FILTER,
    ID_AUTO,
    ID_SELLMIN,
    ID_ITEMS,
    ID_WHERE,
    ID_ITEMSEARCH = ID_WHERE + 2,
    ID_NEWKIND,
    ID_NEWITEM,
    ID_ITEMADD,
    ID_SHOWBY,
    ID_SHOWMODEL,
    ID_SHOWCOLOR,
    ID_ACTS,
    ID_LOG,
    ID_QDROP,
    ID_QFIRST,
    ID_QPAUSE
};

enum { TM_STEP = 1, TM_AFTER, TM_POLL, TM_APPS, TM_NEXT };

static const int COLUMNS = 20;

static void Log(const char* fmt, ...) {
    FILE* f = _wfopen(g_logPath, L"a");
    if (!f)
        return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fclose(f);
}

static void Trampoline(void* c) {
    (*(std::function<void()>*)c)();
}

static bool RunOnMain(std::function<void()> fn, UINT ms = 15000) {
    return g_api->RunOnMain(Trampoline, &fn, ms);
}

// ---------------------------------------------------------------- Settings (CDSTrainer.ini)
// They are stored in the user's AppData folder, so that the trainer folder can be moved or replaced. Up to 0.26.0 the
// file was called CDTrainer.ini, and up to 0.20.0 it was next to the trainer; it is moved over once. If AppData cannot
// be used, the settings stay in the trainer folder.
static void FindSettings(const wchar_t* trainerDir) {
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

static int IniInt(const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(L"Settings", key, def, g_iniPath);
}

static void IniSet(const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(L"Settings", key, v.c_str(), g_iniPath);
}

static std::wstring IniStr(const wchar_t* key) {
    wchar_t b[512];
    GetPrivateProfileStringW(L"Settings", key, L"", b, 512, g_iniPath);
    return b;
}

static void SetPending(const std::wstring& id, int flags) {
    if (flags)
        g_pending[id] = {flags, 0};
    else
        g_pending.erase(id);
    WritePrivateProfileStringW(L"FinishAfterGarage", id.c_str(), flags ? std::to_wstring(flags).c_str() : nullptr,
                               g_iniPath);
}

// Vehicles the user has locked: nothing in this window changes or ticks them.
static std::set<std::wstring> g_own;

static void LoadOwn() {
    std::vector<wchar_t> b(65536);
    GetPrivateProfileStringW(L"LockedVehicles", nullptr, L"", b.data(), (DWORD)b.size(), g_iniPath);
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1)
        g_own.insert(k);
}

static void SetOwn(const std::wstring& id, bool on) {
    if (on)
        g_own.insert(id);
    else
        g_own.erase(id);
    WritePrivateProfileStringW(L"LockedVehicles", id.c_str(), on ? L"1" : nullptr, g_iniPath);
}

// Vehicles waiting for a free sales space, in this order, each with the options of its future ad. They are kept in the
// settings; those of another save are ignored.
// Retry, why: after a failed attempt
struct Waiting {
    std::wstring id;
    game::SaleOptions opt;
    bool photos = true;
    int tries = 0;
    DWORD retry = 0;
    std::wstring why;
};

static std::vector<Waiting> g_waiting;
static std::map<std::wstring, int> g_places;  // position in the queue, only vehicles of this save
static bool g_paused, g_frontLoaded = true;
static DWORD g_queueAt;

static Waiting* FindWaiting(const std::wstring& id) {
    for (auto& w : g_waiting)
        if (w.id == id)
            return &w;
    return nullptr;
}

static void MarkWaiting(std::vector<game::Car>& cars) {
    std::set<std::wstring> here;
    for (auto& c : cars)
        here.insert(c.id);
    g_places.clear();
    for (auto& w : g_waiting)
        if (here.count(w.id)) {
            int n = (int)g_places.size() + 1;
            g_places[w.id] = n;
        }
    for (auto& c : cars) {
        bool in = g_places.count(c.id);
        if (in && c.lock == game::L_FREE)
            c.lock = game::L_WAITING;
        else if (!in && c.lock == game::L_WAITING)
            c.lock = game::L_FREE;
    }
}

static void MarkOwn(std::vector<game::Car>& cars) {
    for (auto& c : cars)
        if (g_own.count(c.id))
            c.lock = game::L_BY_USER;
    MarkWaiting(cars);
}

static void LoadQueue() {
    std::vector<wchar_t> b(65536);
    GetPrivateProfileStringW(L"SaleQueue", nullptr, L"", b.data(), (DWORD)b.size(), g_iniPath);
    std::vector<std::pair<int, Waiting>> list;
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1) {
        wchar_t t[128] = L"";
        GetPrivateProfileStringW(L"SaleQueue", k, L"", t, 128, g_iniPath);
        int at, range, own, fixed, leasing, online, warranty, photos;
        if (swscanf(t, L"%d,%d,%d,%d,%d,%d,%d,%d", &at, &range, &own, &fixed, &leasing, &online, &warranty, &photos) !=
                8 ||
            range < 0 || range > game::PRICE_OWN)
            continue;
        Waiting w;
        w.id = k;
        w.opt.range = range;
        w.opt.own = own;
        w.opt.fixed = fixed;
        w.opt.leasing = leasing;
        w.opt.online = online;
        w.opt.warranty = warranty;
        w.photos = photos;
        list.push_back({at, w});
    }
    std::stable_sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.first < b.first; });
    for (auto& x : list)
        g_waiting.push_back(x.second);
    g_paused = IniInt(L"SaleQueuePaused", 0) != 0;
}

static void QueueChanged() {  // stores the queue and marks its vehicles in the table data
    WritePrivateProfileStringW(L"SaleQueue", nullptr, nullptr, g_iniPath);
    int n = 0;
    for (auto& w : g_waiting) {
        wchar_t t[128];
        swprintf(t, 128, L"%d,%d,%d,%d,%d,%d,%d,%d", ++n, w.opt.range, (int)w.opt.own, w.opt.fixed, w.opt.leasing,
                 w.opt.online, w.opt.warranty, w.photos);
        WritePrivateProfileStringW(L"SaleQueue", w.id.c_str(), t, g_iniPath);
    }
    MarkWaiting(g_snap.cars);
}

static void SetPaused(bool on) {
    g_paused = on;
    IniSet(L"SaleQueuePaused", on ? L"1" : L"0");
    if (!on)
        for (auto& w : g_waiting)
            w.retry = 0;
}

static void Enqueue(const std::wstring& id, const game::SaleOptions& opt, bool photos) {
    if (g_places.empty() && g_paused)
        SetPaused(false);  // a new queue starts running
    if (!FindWaiting(id)) {
        Waiting w;
        w.id = id;
        g_waiting.push_back(w);
    }
    Waiting* w = FindWaiting(id);
    w->opt = opt;
    w->photos = photos;
    QueueChanged();
}

static void Unqueue(const std::wstring& id) {
    size_t n = g_waiting.size();
    g_waiting.erase(std::remove_if(g_waiting.begin(), g_waiting.end(), [&](const Waiting& w) { return w.id == id; }),
                    g_waiting.end());
    if (g_waiting.size() != n)
        QueueChanged();
}

static void Postpone(const std::wstring& id, const std::wstring& why) {  // the others go first meanwhile
    if (Waiting* w = FindWaiting(id)) {
        w->tries++;
        w->why = why;
        w->retry = (GetTickCount() + std::min(w->tries, 10) * 60000) | 1;
    }
}

static void LoadPending() {
    std::vector<wchar_t> b(32768);
    GetPrivateProfileStringW(L"FinishAfterGarage", nullptr, L"", b.data(), (DWORD)b.size(), g_iniPath);
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1) {
        int f = (int)GetPrivateProfileIntW(L"FinishAfterGarage", k, 0, g_iniPath);
        if (f)
            g_pending[k] = {f, 0};
    }
}

// ---------------------------------------------------------------- Window helpers
static void Status(const std::wstring& s) {
    SetWindowTextW(hStatus, s.c_str());
}

static HWND hActs, hLog;
static std::deque<std::pair<std::wstring, std::wstring>> g_events;  // activity list; latest events: time and text

static void SetCell(HWND list, int row, int column, const std::wstring& t) {
    wchar_t old[512] = L"";
    ListView_GetItemText(list, row, column, old, 512);
    if (t != old)
        ListView_SetItemText(list, row, column, (wchar_t*)t.c_str());
}

static void Report(const std::wstring& s) {  // a status that is also kept in the list of events
    Status(s);
    if (!g_events.empty() && g_events.front().second == s)
        return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t at[16];
    swprintf(at, 16, L"%02d:%02d", t.wHour, t.wMinute);
    g_events.push_front({at, s});
    if (g_events.size() > 100)
        g_events.pop_back();
    LVITEMW it{};
    it.mask = LVIF_TEXT;
    it.pszText = (wchar_t*)at;
    ListView_InsertItem(hLog, &it);
    SetCell(hLog, 0, 1, s);
    while (ListView_GetItemCount(hLog) > (int)g_events.size())
        ListView_DeleteItem(hLog, ListView_GetItemCount(hLog) - 1);
}

static HWND g_hot;  // button under the mouse

static LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_MOUSEMOVE && g_hot != h) {
        g_hot = h;
        InvalidateRect(h, nullptr, FALSE);
        TRACKMOUSEEVENT t{};
        t.cbSize = sizeof(t);
        t.dwFlags = TME_LEAVE;
        t.hwndTrack = h;
        TrackMouseEvent(&t);
    }
    if (m == WM_MOUSELEAVE) {
        if (g_hot == h)
            g_hot = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_LBUTTONDBLCLK)
        m = WM_LBUTTONDOWN;  // fast clicks on + and - all count
    if (m == WM_NCDESTROY)
        pRemoveWindowSubclass(h, ButtonProc, id);
    return pDefSubclassProc(h, m, wp, lp);
}

static HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec = -1, DWORD ex = 0,
                HWND parent = nullptr) {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | st, 0, 0, 10, 10,
                             parent ? parent : g_content, (HMENU)(INT_PTR)id, g_self, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    if ((st & BS_TYPEMASK) == BS_OWNERDRAW && !wcscmp(cls, L"BUTTON"))
        pSetWindowSubclass(c, ButtonProc, 2, 0);
    if (sec >= 0)
        g_secCtl[sec].push_back(c);
    return c;
}

// Controls whose text follows the selected language
static std::vector<std::pair<HWND, std::wstring>> g_texts;

static HWND TCtl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec = -1) {
    HWND c = Ctl(cls, L"", st, id, sec);
    g_texts.push_back({c, text});
    return c;
}

static std::wstring Pct(double v) {
    return std::to_wstring((int)std::floor(v * 100 + 0.0001)) + L" %";
}

static std::wstring Num(double v) {  // 1234567 -> 1'234'567
    std::wstring s = std::to_wstring((long long)std::llround(std::fabs(v)));
    for (int i = (int)s.size() - 3; i > 0; i -= 3)
        s.insert(i, L"'");
    return (std::llround(v) < 0 ? L"-" : L"") + s;
}

static std::wstring Signed(double v) {
    return (std::llround(v) > 0 ? L"+" : L"") + Num(v);
}

static bool IsOn(HWND h) {
    return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static std::wstring NameById(const std::wstring& id) {
    for (auto& c : g_snap.cars)
        if (c.id == id)
            return c.name;
    return L"";
}

static bool InGarage(const std::wstring& id) {
    for (auto& c : g_snap.cars)
        if (c.id == id)
            return c.garage;
    return false;
}

static void RedrawHeads();
static void Layout();

static void ShowCurrent() {  // shown on the third choice of "Apply to"
    static std::wstring shown;
    std::wstring s = (g_sitting ? L"1" : L"0") + g_lastId + NameById(g_lastId);
    if (s != shown) {
        shown = s;
        if (hScope[2])
            InvalidateRect(hScope[2], nullptr, FALSE);
    }
}

static std::set<std::wstring> Chosen() {  // the ticked vehicles in the list
    std::set<std::wstring> r;
    for (int i = 0; i < ListView_GetItemCount(hList) && i < (int)g_rows.size(); i++)
        if (ListView_GetCheckState(hList, i))
            r.insert(g_snap.cars[g_rows[i]].id);
    return r;
}

// For restoring the ticks
static std::set<std::wstring> Checked() {
    std::set<std::wstring> r = Chosen();
    r.insert(g_hiddenTicks.begin(), g_hiddenTicks.end());
    return r;
}

static std::wstring ZoneName(int z) {
    return T(z == game::ZONE_WAREHOUSE      ? L"Warehouse parking"
             : z == game::ZONE_SIDE         ? L"Side parking"
             : z == game::ZONE_FRONT        ? L"Front parking"
             : z == game::ZONE_TUNING       ? L"Tuning garage parking"
             : z == game::PLACE_TRANSPORTER ? L"Tow Transporter"
             : z == game::PLACE_GARAGE      ? L"Underground garage"
             : z == game::PLACE_OFFICE      ? L"Transporter place behind the office"
             : z == game::PLACE_WHOLESALER  ? L"Transporter place at the wholesaler"
                                            : L"My position (next to the driver's door)");
}

static std::wstring PlaceName(const game::Car& c) {  // empty if the vehicle is not on a known place
    static const wchar_t* zones[] = {L"photo studio", L"paint booth",    L"car wash",      L"body workshop",
                                     L"lift",         L"air compressor", L"fuel dispenser"};
    int p = c.place;
    std::wstring n;
    if (p < 0)
        return L"";
    if (p < 7)
        n = T(zones[p]);
    else if (p <= game::ZONE_TUNING || p == game::PLACE_OFFICE || p == game::PLACE_WHOLESALER)
        n = ZoneName(p);
    else
        n = T(p == game::PLACE_GARAGE        ? L"underground garage"
              : p == game::PLACE_LOADING     ? L"loading space for the transporter"
              : p == game::PLACE_TRANSPORTER ? L"Tow Transporter"
              : p == game::PLACE_TOWTRUCK    ? L"tow truck"
              : p == game::PLACE_TUNING      ? L"tuning workshop"
              : p == game::PLACE_SHOWROOM    ? L"showroom"
                                             : L"parking space");
    return c.spot.empty() ? n : n + L", " + T(L"no. {0}", {game::W(c.spot)});
}

static std::wstring StateText(const game::Car& c) {
    if (g_job.count(c.id))
        return T(L"in the current job");
    if (auto q = g_places.find(c.id); q != g_places.end() && c.lock != game::L_FOR_SALE)
        return T(L"waiting for a sales space (no. {0})", {std::to_wstring(q->second)}) +
               (c.lock == game::L_WAITING ? L"" : L", " + T(game::W(game::LockText(c.lock))));
    if (c.lock == game::L_IN_USE && c.place >= 0)
        return T(L"in use");
    if (c.lock == game::L_FOR_SALE && c.offer > 0)
        return T(L"FOR SALE: {0} $", {Num(c.offer)}) + (c.fresh ? L", " + T(L"new vehicle") : L"");
    if (c.lock == game::L_BY_USER && c.offer > 0)
        return T(L"FOR SALE: {0} $", {Num(c.offer)}) + L", " + T(game::W(game::LockText(c.lock)));
    if (c.lock != game::L_FREE)
        return T(game::W(game::LockText(c.lock)));
    auto res = g_result.find(c.id);
    if (res != g_result.end())
        return res->second;
    if (c.fresh)
        return T(L"new vehicle");
    return T(c.service ? L"service vehicle \u2013 only when ticked" : L"ready");
}

static void RowText(const game::Car& c, std::wstring (&cols)[COLUMNS]) {
    std::wstring kit = !c.slots             ? L"?"
                       : c.race == c.slots  ? L"Race"
                       : c.sport == c.slots ? L"Sport"
                                            : T(!c.race && !c.sport ? L"stock" : L"mixed");
    std::wstring plate = (c.state.empty() ? L"" : c.state + L", ") + T(c.plate ? L"new" : L"old");
    std::wstring t[COLUMNS] = {c.name,
                               c.safes ? std::to_wstring(c.safes) : L"\u2013",
                               c.service ? L"\u2013" : T(c.type.c_str()),
                               T(c.color.c_str()),
                               plate,
                               c.service ? L"\u2013" : c.id.substr(0, 6),
                               std::to_wstring(c.year),
                               c.dist < 0 ? L"\u2013" : Num(c.dist) + L" m",
                               Pct(c.condition),
                               Pct(c.paint),
                               Pct(c.body),
                               Pct(c.parts),
                               kit,
                               Pct(c.fuel),
                               Num(c.km),
                               Num(c.value),
                               Pct(c.rating),
                               c.photos < 0 ? L"?"
                               : !c.photos  ? L"\u2013"
                                            : std::to_wstring(c.photos),
                               c.place < 0 ? L"\u2013" : PlaceName(c),
                               StateText(c)};
    for (int k = 0; k < COLUMNS; k++)
        cols[k].swap(t[k]);
}

// Shows g_snap. Rows are reused and only changed cells are written, so nothing flickers.
static void ShowTicks() {  // the check box in the table header: none, some or all
    int can = 0, on = 0, any = 0, sale = 0;
    for (int i = 0; i < ListView_GetItemCount(hList) && i < (int)g_rows.size(); i++) {
        const game::Car& c = g_snap.cars[g_rows[i]];
        bool t = ListView_GetCheckState(hList, i), all = Tickable(c) && c.lock == game::L_FREE && !c.service;
        any += t;
        can += all;
        on += all && t;
        sale += Tickable(c) && HasAd(c);
    }
    if (!can) {
        can = sale;
        on = any;
    }  // only vehicles for sale in the list: the header box is for them
    WPARAM s = !any ? BST_UNCHECKED : on == can ? BST_CHECKED : BST_INDETERMINATE;
    if ((WPARAM)SendMessageW(hTick, BM_GETCHECK, 0, 0) != s)
        SendMessageW(hTick, BM_SETCHECK, s, 0);
    int garage = 0, free = 0;
    for (auto& c : g_snap.cars) {
        garage += c.garage;
        free += c.lock == game::L_FREE;
    }
    std::wstring t =
        T(L"{0} vehicles \u00B7 {1} editable \u00B7 {2} in the underground garage \u00B7 {3} ticked",
          {std::to_wstring(g_snap.cars.size()), std::to_wstring(free), std::to_wstring(garage), std::to_wstring(any)});
    if (g_rows.size() != g_snap.cars.size())
        t = T(L"{0} of {1} found", {std::to_wstring(g_rows.size()), std::to_wstring(g_snap.cars.size())}) +
            L" \u00B7 " + T(L"{0} ticked", {std::to_wstring(any)}) +
            (g_hiddenTicks.empty() ? L""
                                   : T(L" (+ {0} hidden, not included)", {std::to_wstring(g_hiddenTicks.size())}));
    wchar_t old[256] = L"";
    GetWindowTextW(hCount, old, 256);
    if (t != old)
        SetWindowTextW(hCount, t.c_str());
    RedrawHeads();
}

// Filter next to the search field
static HWND hFilter, hSellSite, hSellOnline, hHaggle, hHaggleLabel, hSellMin, hSellMinLabel, hSellMinUnit, hSellHint,
    hShow, hShowBy, hShowModel, hShowColor, hShowLabel[3], hTrucks, hSafes, hPicks, hUnlock;
static const wchar_t* const FILTERS[] = {L"All vehicles",
                                         L"Editable",
                                         L"New vehicles",
                                         L"For sale",
                                         L"Locked by you",
                                         L"Not editable right now",
                                         L"In the underground garage",
                                         L"With a safe",
                                         L"Waiting for a sales space"};

static bool Shown(const game::Car& c, int filter) {
    bool sale = c.lock == game::L_FOR_SALE || c.offer > 0;
    switch (filter) {
    case 1:
        return c.lock == game::L_FREE;
    case 2:
        return c.fresh;
    case 3:
        return sale;
    case 4:
        return c.lock == game::L_BY_USER;
    case 5:
        return c.lock != game::L_FREE && c.lock != game::L_BY_USER && c.lock != game::L_WAITING && !sale;
    case 6:
        return c.garage;
    case 7:
        return c.safes > 0;
    case 8:
        return g_places.count(c.id) > 0;
    }
    return true;
}

// Search: every word has to occur in one of the text columns.
static std::wstring Lower(std::wstring s) {
    CharLowerBuffW(s.data(), (DWORD)s.size());
    return s;
}

static void ApplySearch(const std::set<std::wstring>& keep) {
    wchar_t t[64] = L"";
    if (hSearch)
        GetWindowTextW(hSearch, t, 64);
    std::vector<std::wstring> words;
    {
        std::wstring s = Lower(t) + L" ", w;
        for (wchar_t c : s)
            if (c == L' ') {
                if (!w.empty())
                    words.push_back(w);
                w.clear();
            } else
                w += c;
    }
    int filter = hFilter ? (int)SendMessageW(hFilter, CB_GETCURSEL, 0, 0) : 0;
    g_rows.clear();
    g_hiddenTicks.clear();
    for (size_t i = 0; i < g_snap.cars.size(); i++) {
        const game::Car& c = g_snap.cars[i];
        bool hit = Shown(c, filter);
        if (hit && !words.empty()) {
            std::wstring cols[COLUMNS], text = c.safes ? T(L"Safe") + L"\n" : L"";
            RowText(c, cols);
            for (int k : {0, 2, 3, 4, 5, 6, 12, 18, 19})
                text += cols[k] + L"\n";
            text = Lower(text);
            for (auto& w : words)
                hit = hit && text.find(w) != text.npos;
        }
        if (hit)
            g_rows.push_back((int)i);
        else if (Tickable(c) && keep.count(c.id))
            g_hiddenTicks.insert(c.id);
    }
}

static void Fill(const std::set<std::wstring>& keep) {
    g_filling = true;
    ApplySearch(keep);
    bool recolor = false;
    int n = (int)g_rows.size(), have = ListView_GetItemCount(hList);
    while (have > n)
        ListView_DeleteItem(hList, --have);
    for (int i = 0; i < n; i++) {
        const game::Car& c = g_snap.cars[g_rows[i]];
        std::wstring cols[COLUMNS];
        RowText(c, cols);
        if (i >= have) {
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = i;
            it.pszText = (wchar_t*)L"";
            ListView_InsertItem(hList, &it);
        }
        for (int k = 0; k < COLUMNS; k++) {
            wchar_t old[256] = L"";
            ListView_GetItemText(hList, i, k, old, 256);
            if (cols[k] != old)
                ListView_SetItemText(hList, i, k, (wchar_t*)cols[k].c_str());
        }
        BOOL on = Tickable(c) && keep.count(c.id);
        if (!!ListView_GetCheckState(hList, i) != !!on)
            ListView_SetCheckState(hList, i, on);
        LPARAM lock = c.lock + (c.fresh ? 100 : 0) + (g_job.count(c.id) ? 1000 : 0);
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = i;
        ListView_GetItem(hList, &it);
        if (it.lParam != lock) {
            it.lParam = lock;
            ListView_SetItem(hList, &it);
            recolor = true;
        }
    }
    g_filling = false;
    if (recolor)
        InvalidateRect(hList, nullptr, FALSE);
    ShowTicks();
}

// Sorting by a column title: first click ascending, second descending, third back to the usual order (free vehicles
// first, nearest on top) Shift+click adds a column that decides between rows that are the same so far.
struct SortKey {
    int column;
    bool down;
};

static std::vector<SortKey> g_sort;
static const wchar_t* const TITLES[COLUMNS] = {L"Vehicle", L"Safe",        L"Type",     L"Color",     L"Plates",
                                               L"No.",     L"Year",        L"Distance", L"Condition", L"Paint",
                                               L"Body",    L"Technical",   L"Parts",    L"Fuel",      L"km",
                                               L"Value",   L"Game rating", L"Photos",   L"Location",  L"Status"};

static std::wstring SortMark(int column) {
    for (size_t k = 0; k < g_sort.size(); k++)
        if (g_sort[k].column == column)
            return (g_sort[k].down ? L"\u2193" : L"\u2191") + (g_sort.size() > 1 ? std::to_wstring(k + 1) : L"") + L" ";
    return L"";
}

static void SetHeaders() {
    for (int i = 0; i < COLUMNS; i++) {
        std::wstring t = (i ? L"" : L"       ") + SortMark(i) + T(TITLES[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (wchar_t*)t.c_str();
        ListView_SetColumn(hList, i, &c);
    }
    static const wchar_t* const acts[5] = {L"Activity", L"Vehicle", L"Status", L"Time", L"Event"};
    for (int i = 0; i < 5; i++) {
        std::wstring t = T(acts[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (wchar_t*)t.c_str();
        ListView_SetColumn(i < 3 ? hActs : hLog, i < 3 ? i : i - 3, &c);
    }
}

static void SortTable(std::vector<game::Car>& cars) {
    if (g_sort.empty())
        return;

    struct Value {
        double n;
        std::wstring s;
    };

    struct Key {
        std::vector<Value> v;
        int at;
    };

    std::vector<Key> keys;
    for (auto& c : cars) {
        std::wstring t[COLUMNS];
        RowText(c, t);
        Key key{{}, (int)keys.size()};
        for (auto& by : g_sort) {
            Value k{0, L""};
            switch (by.column) {
            case 1:
                k.n = -c.safes;
                break;  // first click: vehicles with a safe on top
            case 6:
                k.n = c.year;
                break;
            case 7:
                k.n = c.dist;
                break;
            case 8:
                k.n = c.condition;
                break;
            case 9:
                k.n = c.paint;
                break;
            case 10:
                k.n = c.body;
                break;
            case 11:
                k.n = c.parts;
                break;
            case 13:
                k.n = c.fuel;
                break;
            case 14:
                k.n = c.km;
                break;
            case 15:
                k.n = c.value;
                break;
            case 16:
                k.n = c.rating;
                break;
            case 17:
                k.n = c.photos;
                break;
            default:
                k.s = t[by.column];
            }
            key.v.push_back(k);
        }
        keys.push_back(key);
    }
    std::stable_sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) {
        for (size_t i = 0; i < g_sort.size(); i++) {
            const Value &x = a.v[i], &y = b.v[i];
            const bool down = g_sort[i].down;
            if (g_sort[i].column == 7 && (x.n < 0) != (y.n < 0))
                return y.n < 0;  // without a distance (garage): always at the end
            if (x.n != y.n)
                return down ? x.n > y.n : x.n < y.n;
            int c = CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, x.s.c_str(), -1,
                                   y.s.c_str(), -1) -
                    CSTR_EQUAL;
            if (c)
                return down ? c > 0 : c < 0;
        }
        return false;
    });
    std::vector<game::Car> r;
    for (auto& k : keys)
        r.push_back(cars[k.at]);
    cars.swap(r);
}

static void ShowSpaces();

static void FillZones() {
    ShowSpaces();
    auto fill = [](HWND box, std::vector<int>& known, std::vector<std::wstring>& shown, const wchar_t* key,
                   bool parkingOnly) {
        if (SendMessageW(box, CB_GETDROPPEDSTATE, 0, 0))
            return;
        int sel = (int)SendMessageW(box, CB_GETCURSEL, 0, 0),
            keep = sel >= 0 && sel < (int)known.size() ? known[sel] : IniInt(key, 0), now = 0;
        std::vector<int> zones{game::ZONE_POSITION};
        std::vector<std::wstring> names{ZoneName(game::ZONE_POSITION)};
        for (auto& a : g_snap.areas) {
            if (a.type == game::PLACE_SHOWROOM || (parkingOnly && a.type > game::ZONE_TUNING))
                continue;
            zones.push_back(a.type);
            names.push_back(ZoneName(a.type) + L" \u2013 " +
                            (a.type >= game::PLACE_OFFICE ? T(a.free ? L"free" : L"occupied")
                             : a.total ? T(L"{0} of {1} free", {std::to_wstring(a.free), std::to_wstring(a.total)})
                                       : T(a.type == game::PLACE_TRANSPORTER ? L"without trailer"
                                           : a.remote                        ? L"far away, is loaded first"
                                                                             : L"too far away")));
        }
        if (names == shown && sel >= 0)
            return;
        shown = names;
        known = zones;
        SendMessageW(box, CB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < zones.size(); i++) {
            SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)names[i].c_str());
            if (zones[i] == keep)
                now = (int)i;
        }
        SendMessageW(box, CB_SETCURSEL, now, 0);
    };
    static std::vector<std::wstring> a, b;
    fill(hZone, g_zones, a, L"TeleportTarget", false);
    fill(hNewZone, g_newZones, b, L"SpawnTarget", true);
}

// Brands and models of the drop-down lists for a new vehicle
static std::wstring BrandText() {
    wchar_t t[64] = L"";
    int i = (int)SendMessageW(hBrand, CB_GETCURSEL, 0, 0);
    if (i >= 0)
        SendMessageW(hBrand, CB_GETLBTEXT, i, (LPARAM)t);
    return t;
}

static int SpawnModel() {
    int i = (int)SendMessageW(hModel, CB_GETCURSEL, 0, 0);
    return i < 0 ? -1 : (int)SendMessageW(hModel, CB_GETITEMDATA, i, 0);
}

static void FillModels(int select) {
    std::wstring brand = BrandText();
    int now = 0;
    SendMessageW(hModel, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::MODEL_COUNT; i++)
        if (brand == game::MODELS[i].brand) {
            int at = (int)SendMessageW(hModel, CB_ADDSTRING, 0, (LPARAM)game::MODELS[i].name);
            SendMessageW(hModel, CB_SETITEMDATA, at, i);
            if (i == select)
                now = at;
        }
    SendMessageW(hModel, CB_SETCURSEL, now, 0);
}

static bool Refresh(bool quiet = false) {
    std::set<std::wstring> keep = Checked();
    game::Snapshot s;
    if (!RunOnMain([&] { s = game::TakeSnapshot(); })) {
        Status(T(L"The game is not responding right now (loading?). Try again in a moment."));
        return false;
    }
    MarkOwn(s.cars);
    SortTable(s.cars);
    g_snap = s;
    g_live = GetTickCount();
    Fill(keep);
    FillZones();
    ShowCurrent();
    if (!s.err.empty()) {
        Log("%s", s.err.c_str());
        Status(T(game::W(s.err)));
        return false;
    }
    int free = 0, garage = 0;
    for (auto& c : g_snap.cars)
        if (c.lock == game::L_FREE) {
            free++;
            garage += c.garage;
        }
    if (!quiet)
        Status(T(L"{0} own vehicles, {1} of them editable ({2} in the garage).",
                 {std::to_wstring(g_snap.cars.size()), std::to_wstring(free), std::to_wstring(garage)}) +
               (s.dlc ? L"" : T(L" Sport and race parts are not available without the tuning DLC.")));
    return true;
}

// New data from the running game. The order stays as it is while the mouse is over the list.
static void LiveUpdate(game::Snapshot& s) {
    if (!s.err.empty())
        return;
    MarkOwn(s.cars);
    std::set<std::wstring> keep = Checked();
    if (g_resultAt && GetTickCount() - g_resultAt > 60000) {
        g_result.clear();
        g_resultAt = 0;
    }
    POINT p;
    RECT r;
    GetCursorPos(&p);
    GetWindowRect(hList, &r);
    if (PtInRect(&r, p) && GetForegroundWindow() == g_wnd) {
        std::map<std::wstring, int> at;
        for (size_t i = 0; i < g_snap.cars.size(); i++)
            at[g_snap.cars[i].id] = (int)i;
        auto pos = [&](const game::Car& c) {
            auto f = at.find(c.id);
            return f == at.end() ? 1 << 30 : f->second;
        };
        std::stable_sort(s.cars.begin(), s.cars.end(),
                         [&](const game::Car& a, const game::Car& b) { return pos(a) < pos(b); });
    } else
        SortTable(s.cars);
    g_snap = s;
    Fill(keep);
    FillZones();
    ShowCurrent();
}

// A click sorts by one column: ascending, descending, off. Shift+click does the same for one more column.
static void SortBy(int column, bool more) {
    if (column < 0 || column >= COLUMNS)
        return;
    auto at = std::find_if(g_sort.begin(), g_sort.end(), [&](const SortKey& k) { return k.column == column; });
    if (!more && !(g_sort.size() == 1 && at != g_sort.end()))
        g_sort = {{column, false}};
    else if (at == g_sort.end())
        g_sort.push_back({column, false});
    else if (!at->down)
        at->down = true;
    else
        g_sort.erase(at);
    std::wstring by, down;
    for (auto& k : g_sort) {
        by += (by.empty() ? L"" : L"|") + std::wstring(TITLES[k.column]);
        down += k.down ? L"1" : L"0";
    }
    IniSet(L"SortBy", by);
    IniSet(L"SortDown", down.empty() ? L"0" : down);
    std::set<std::wstring> keep = Checked();
    if (g_sort.empty())
        game::SortCars(g_snap.cars);
    else
        SortTable(g_snap.cars);
    SetHeaders();
    Fill(keep);
}

// All vehicles that can be edited, or none. The tow vehicles are left out here like everywhere else where "all" is
// meant.
static void TickAll(bool on) {
    std::set<std::wstring> keep = g_hiddenTicks;  // the search limits this to the vehicles found
    if (on)
        for (int i : g_rows) {
            auto& c = g_snap.cars[i];
            if (Tickable(c) && c.lock == game::L_FREE && !c.service)
                keep.insert(c.id);
        }
    if (on && keep.size() == g_hiddenTicks.size())
        for (int i : g_rows)
            if (HasAd(g_snap.cars[i]))
                keep.insert(g_snap.cars[i].id);
    Fill(keep);
    if (!g_busy)
        Status(T(L"{0} vehicles ticked.", {std::to_wstring(Chosen().size())}));
}

// The vehicles of a job lose their ticks, so that the next one can be prepared.
static void Untick(const std::vector<std::wstring>& ids) {
    std::set<std::wstring> keep = Checked();
    g_jobTicks.clear();
    for (auto& id : ids)
        if (keep.erase(id))
            g_jobTicks.insert(id);
    Fill(keep);
}

static void ReleaseVehicle(const std::wstring& id, bool untick = false) {  // untick: for good
    g_job.erase(id);
    if (untick)
        g_jobTicks.erase(id);
    Fill(Checked());
}

// End of the last job: the ticks come back, unless others have been set meanwhile
static void ReleaseAll() {
    g_job.clear();
    std::set<std::wstring> keep = Checked();
    if (!g_plans.empty()) {
        Fill(keep);
        return;
    }
    Fill(keep.empty() ? g_jobTicks : keep);
    g_jobTicks.clear();
}

// Takes a vehicle out of all jobs, except for what is being done with it right now
static void DropFromJobs(const std::wstring& id) {
    auto drop = [&](auto& ids) {
        size_t n = ids.size();
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
        return n - ids.size();
    };
    if (size_t n = drop(g_queue)) {
        g_total -= (int)n;
        g_job.erase(id);
    }
    g_photos.erase(std::remove_if(g_photos.begin(), g_photos.end(), [&](auto& p) { return p.first == id; }),
                   g_photos.end());
    for (auto& p : g_plans)
        drop(p.ids);
    g_plans.erase(
        std::remove_if(g_plans.begin(), g_plans.end(), [](const Job& p) { return !p.spawn && p.ids.empty(); }),
        g_plans.end());
    g_jobTicks.erase(id);
}

static void ShowForSale(const std::wstring& id, double price) {  // right away, without reading all vehicles again
    for (auto& c : g_snap.cars)
        if (c.id == id) {
            c.lock = game::L_FOR_SALE;
            c.offer = price;
        }
}

// Ticks all vehicles in the list whose condition is below the limit
static void TickWorn() {
    wchar_t t[8] = L"";
    GetWindowTextW(hLimit, t, 8);
    int limit = *t ? std::min(std::max(_wtoi(t), 1), 100) : 100;
    SetWindowTextW(hLimit, std::to_wstring(limit).c_str());
    IniSet(L"ConditionLimit", std::to_wstring(limit));
    std::set<std::wstring> keep = g_hiddenTicks;
    size_t before = keep.size();
    for (int i : g_rows) {
        auto& c = g_snap.cars[i];
        if (c.lock == game::L_FREE && !c.service && c.condition < limit / 100.0 - 1e-9)
            keep.insert(c.id);
    }
    Fill(keep);
    if (!g_busy)
        Status(T(L"{0} vehicles with a condition below {1} % ticked.",
                 {std::to_wstring(keep.size() - before), std::to_wstring(limit)}));
}

// Ctrl+click ticks or unticks a row, Shift+click does the same for everything between the last click and this row.
static std::wstring g_anchor;
static bool g_anchorOn = true;

static LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_NCDESTROY)
        pRemoveWindowSubclass(h, ListProc, id);
    if (m != WM_LBUTTONDOWN && m != WM_LBUTTONDBLCLK)
        return pDefSubclassProc(h, m, wp, lp);
    LVHITTESTINFO t{};
    t.pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
    int row = ListView_SubItemHitTest(h, &t);
    if (row < 0 || row >= (int)g_rows.size())
        return pDefSubclassProc(h, m, wp, lp);
    std::wstring car = g_snap.cars[g_rows[row]].id;
    bool ctrl = wp & MK_CONTROL, shift = wp & MK_SHIFT;
    if (!ctrl && !shift) {
        bool was = ListView_GetCheckState(h, row);
        LRESULT r = pDefSubclassProc(h, m, wp, lp);
        g_anchor = car;
        g_anchorOn = true;
        if (row < ListView_GetItemCount(h) && was && !ListView_GetCheckState(h, row))
            g_anchorOn = false;
        return r;
    }
    SetFocus(h);
    ListView_SetItemState(h, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    int from = row;
    if (shift)
        for (size_t i = 0; i < g_rows.size(); i++)
            if (g_snap.cars[g_rows[i]].id == g_anchor)
                from = (int)i;
    bool on = shift ? g_anchorOn : !ListView_GetCheckState(h, row);
    if (!Tickable(g_snap.cars[g_rows[row]]) && !shift) {
        Status(T(L"This vehicle is not touched: ") + StateText(g_snap.cars[g_rows[row]]));
        return 0;
    }
    g_filling = true;
    for (int i = std::min(from, row); i <= std::max(from, row); i++)
        if (Tickable(g_snap.cars[g_rows[i]]))
            ListView_SetCheckState(h, i, on);
    g_filling = false;
    ShowTicks();
    if (!shift) {
        g_anchor = car;
        g_anchorOn = on;
    }
    return 0;
}

// Right-click on a vehicle: lock or unlock it, or all ticked ones
static void LockMenu(int row) {
    if (row < 0 || row >= (int)g_rows.size())
        return;
    game::Car car = g_snap.cars[g_rows[row]];
    std::set<std::wstring> ticked = Chosen();
    bool own = g_own.count(car.id);
    HMENU m = CreatePopupMenu();
    POINT p;
    GetCursorPos(&p);
    AppendMenuW(m, MF_STRING, 1, T(own ? L"Unlock {0}" : L"Lock {0}", {car.name}).c_str());
    if (ticked.size() > 1 && ticked.count(car.id))
        AppendMenuW(m, MF_STRING, 2, T(L"Lock all {0} ticked vehicles", {std::to_wstring(ticked.size())}).c_str());
    if (g_own.size() > 1 && own)
        AppendMenuW(m, MF_STRING, 3, T(L"Unlock all vehicles").c_str());
    if (g_places.count(car.id) && !g_job.count(car.id))
        AppendMenuW(m, MF_STRING, 4, T(L"Remove {0} from the sale queue", {car.name}).c_str());
    SetForegroundWindow(g_wnd);
    int a = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_wnd, nullptr);
    DestroyMenu(m);
    if (!a)
        return;
    if (a == 4) {
        Unqueue(car.id);
        Fill(Checked());
        Status(T(L"{0} is no longer in the sale queue.", {car.name}));
        return;
    }
    if (a == 1) {
        SetOwn(car.id, !own);
        if (!own) {
            Unqueue(car.id);
            DropFromJobs(car.id);
        }
    }
    if (a == 2)
        for (auto& id : ticked) {
            SetOwn(id, true);
            Unqueue(id);
            DropFromJobs(id);
        }
    if (a == 3) {
        std::set<std::wstring> all = g_own;
        for (auto& c : g_snap.cars)
            if (all.count(c.id))
                SetOwn(c.id, false);
    }  // only those of this save
    ListView_SetItemState(hList, -1, 0, LVIS_SELECTED);
    Refresh(true);  // the selection would hide the color
    Status(a == 3 ? T(L"All vehicles are unlocked.")
           : a == 2
               ? T(L"{0} vehicles are locked. Nothing changes them until you unlock them.",
                   {std::to_wstring(ticked.size())})
               : T(own ? L"{0} is unlocked." : L"{0} is locked. Nothing changes it until you unlock it.", {car.name}));
}

static void ShowBalance();

// ---------------------------------------------------------------- Language
static int Haggling() {
    return std::max(0, (int)SendMessageW(hHaggle, CB_GETCURSEL, 0, 0));
}

static void ShowSellHint() {
    int h = Haggling();
    SetWindowTextW(
        hSellHint,
        T(h == game::BEST_PRICE
              ? L"Haggling usually ends 5 to 15 % below the ad price. Customers who then pay less than your limit are turned down."
          : h == game::BY_PLAYER
              ? L"Sold are only ads with a fixed price and online offers at the full price. Everyone who wants to negotiate is left to you."
              : L"Customers who pay less are turned down. Locked vehicles are not sold; leasing requests are left to you.")
            .c_str());
}

// ---------------------------------------------------------------- Showroom
static std::wstring g_showModel;  // preferred model, empty: any

static void FillShowModels() {  // the models of the own vehicles
    std::set<std::wstring> names;
    for (auto& c : g_snap.cars)
        if (!c.service && c.lock != game::L_CUSTOMER && c.lock != game::L_NOT_OWNED)
            names.insert(c.name);
    if (!g_showModel.empty())
        names.insert(g_showModel);
    SendMessageW(hShowModel, CB_RESETCONTENT, 0, 0);
    SendMessageW(hShowModel, CB_ADDSTRING, 0, (LPARAM)T(L"Any").c_str());
    int at = 0, i = 0;
    for (auto& n : names) {
        SendMessageW(hShowModel, CB_ADDSTRING, 0, (LPARAM)n.c_str());
        i++;
        if (n == g_showModel)
            at = i;
    }
    SendMessageW(hShowModel, CB_SETCURSEL, at, 0);
}

static void ShowChanged() {
    int i = (int)SendMessageW(hShowModel, CB_GETCURSEL, 0, 0);
    g_showModel.clear();
    if (i > 0) {
        std::wstring t((size_t)SendMessageW(hShowModel, CB_GETLBTEXTLEN, i, 0) + 1, 0);
        SendMessageW(hShowModel, CB_GETLBTEXT, i, (LPARAM)&t[0]);
        g_showModel = t.c_str();
    }
    IniSet(L"ShowroomModel", g_showModel);
    IniSet(L"ShowroomOrder", std::to_wstring((int)SendMessageW(hShowBy, CB_GETCURSEL, 0, 0)));
    IniSet(L"ShowroomColor", std::to_wstring((int)SendMessageW(hShowColor, CB_GETCURSEL, 0, 0)));
}

// ---------------------------------------------------------------- Inventory and storage

// hCell: the field over a cell while it is edited
static HWND hItems, hCell, hItemHint, hItemSearch, hItemCount, hNewKind, hNewItem, hNewNum, hNewCond, hItemText[4];
static game::ItemList g_items;
static std::vector<int> g_itemRows;
static std::vector<game::CatalogItem> g_catalog;
static int g_itemSort, g_where;
static bool g_itemDown;
static DWORD g_itemsAt;

enum { COL_NAME, COL_KIND, COL_CONDITION, COL_NUMBER, COL_PRICE, COL_DELETE, ITEM_COLUMNS };

static const wchar_t* const KIND_NAMES[game::KINDS] = {L"Car parts", L"Components", L"Consumables",
                                                       L"Other",     L"Decoration", L"Valuables",
                                                       L"Safes",     L"Lockpicks",  L"Tuning"};
static const wchar_t* const ITEM_TITLES[ITEM_COLUMNS] = {L"Item", L"Kind", L"Condition", L"Number", L"Price", L""};

static int Where() {
    return g_where;
}

static int Field(HWND h, int empty, int least, int most) {
    wchar_t t[8] = L"";
    GetWindowTextW(h, t, 8);
    return *t ? std::min(std::max(_wtoi(t), least), most) : empty;
}

static std::wstring ItemKey(const game::Item& i) {
    return i.name + L"|" + game::W(i.id.c_str()) + L"|" + std::to_wstring(i.percent);
}

static void ItemHeaders() {
    for (int i = 0; i < ITEM_COLUMNS; i++) {
        std::wstring t = (i == g_itemSort ? g_itemDown ? L"\u2193 " : L"\u2191 " : L"") +
                         (*ITEM_TITLES[i] ? T(ITEM_TITLES[i]) : L"");
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (wchar_t*)t.c_str();
        ListView_SetColumn(hItems, i, &c);
    }
}

static void FillItems() {  // rows are reused and the selection is kept
    if (hCell)
        return;  // not while a cell is being edited
    std::set<std::wstring> chosen;
    for (int i = -1; (i = ListView_GetNextItem(hItems, i, LVNI_SELECTED)) >= 0;) {
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = i;
        ListView_GetItem(hItems, &it);
        if (it.lParam)
            chosen.insert((const wchar_t*)it.lParam);
    }
    static std::vector<std::wstring> keys;  // the rows point to these
    wchar_t t[64] = L"";
    GetWindowTextW(hItemSearch, t, 64);
    std::wstring find = Lower(t);
    g_itemRows.clear();
    for (size_t i = 0; i < g_items.rows.size(); i++) {
        auto& r = g_items.rows[i];
        if (find.empty() || Lower(r.name + L"\n" + T(KIND_NAMES[r.kind])).find(find) != find.npos)
            g_itemRows.push_back((int)i);
    }
    std::stable_sort(g_itemRows.begin(), g_itemRows.end(), [](int x, int y) {
        auto &a = g_items.rows[x], &b = g_items.rows[y];
        auto text = [](const std::wstring& p, const std::wstring& q) {
            return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, p.c_str(), -1, q.c_str(),
                                  -1) -
                   CSTR_EQUAL;
        };
        double d = g_itemSort == 1   ? text(T(KIND_NAMES[a.kind]), T(KIND_NAMES[b.kind]))
                   : g_itemSort == 2 ? a.percent - b.percent
                   : g_itemSort == 3 ? a.count - b.count
                   : g_itemSort == 4 ? a.price - b.price
                                     : 0;
        if (d == 0)
            d = text(a.name, b.name);
        if (d == 0 && a.percent != b.percent)
            return a.percent > b.percent;
        return g_itemDown ? d > 0 : d < 0;
    });
    std::map<std::wstring, std::set<std::string>> same;
    for (auto& r : g_items.rows)
        same[r.name].insert(r.id);  // some variants of a part have the same name
    std::vector<std::wstring> now;
    for (int i : g_itemRows)
        now.push_back(ItemKey(g_items.rows[i]));
    keys.swap(now);
    SendMessageW(hItems, WM_SETREDRAW, FALSE, 0);
    int have = ListView_GetItemCount(hItems), n = (int)g_itemRows.size();
    while (have > n)
        ListView_DeleteItem(hItems, --have);
    for (int i = 0; i < n; i++) {
        auto& r = g_items.rows[g_itemRows[i]];
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = i;
        it.lParam = (LPARAM)keys[i].c_str();
        if (i >= have)
            ListView_InsertItem(hItems, &it);
        else
            ListView_SetItem(hItems, &it);
        std::wstring c[5] = {
            r.name + (same[r.name].size() > 1 && !r.id.empty() ? L" (" + game::W(r.id.c_str()) + L")" : L""),
            T(KIND_NAMES[r.kind]), std::to_wstring(r.percent) + L" %", std::to_wstring(r.count), Num(r.price)};
        for (int k = 0; k < COL_DELETE; k++) {
            wchar_t old[256] = L"";
            ListView_GetItemText(hItems, i, k, old, 256);
            if (c[k] != old)
                ListView_SetItemText(hItems, i, k, (wchar_t*)c[k].c_str());
        }
        ListView_SetItemState(hItems, i, chosen.count(keys[i]) ? LVIS_SELECTED : 0, LVIS_SELECTED);
    }
    SendMessageW(hItems, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hItems, nullptr, FALSE);
    int all = 0;
    for (auto& r : g_items.rows)
        all += r.count;
    SetWindowTextW(hItemCount, g_items.ok ? T(L"{0} items, {1} of {2} slots used",
                                              {std::to_wstring(all), std::to_wstring(g_items.used),
                                               std::to_wstring(g_items.capacity)})
                                                .c_str()
                                          : T(L"No save loaded").c_str());
}

static void FillNewItems() {  // the items of the chosen kind
    int kind = (int)SendMessageW(hNewKind, CB_GETCURSEL, 0, 0), old = (int)SendMessageW(hNewItem, CB_GETCURSEL, 0, 0),
        select = 0;
    LPARAM before = old >= 0 ? SendMessageW(hNewItem, CB_GETITEMDATA, old, 0) : -1;
    SendMessageW(hNewItem, WM_SETREDRAW, FALSE, 0);
    SendMessageW(hNewItem, CB_RESETCONTENT, 0, 0);
    std::vector<int> in;
    for (size_t i = 0; i < g_catalog.size(); i++)
        if (g_catalog[i].kind == kind)
            in.push_back((int)i);
    std::sort(in.begin(), in.end(), [](int a, int b) {
        return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, g_catalog[a].name.c_str(),
                              -1, g_catalog[b].name.c_str(), -1) == CSTR_LESS_THAN;
    });
    for (int i : in) {
        int at = (int)SendMessageW(hNewItem, CB_ADDSTRING, 0, (LPARAM)g_catalog[i].name.c_str());
        SendMessageW(hNewItem, CB_SETITEMDATA, at, i);
        if (i == before)
            select = at;
    }
    SendMessageW(hNewItem, CB_SETCURSEL, select, 0);
    SendMessageW(hNewItem, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hNewItem, nullptr, TRUE);
}

static void ApplyLanguage() {
    int sel = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    std::wstring code;
    if (sel > 0)
        code = LANGS[sel - 1].code;
    else
        RunOnMain([&] { code = game::GameLanguage(); }, 5000);
    SelectLanguage(code);
    SetWindowTextW(g_wnd, (std::wstring(L"Car Dealer Simulator Trainer (") + VERSION + L")").c_str());
    for (auto& t : g_texts)
        SetWindowTextW(t.first, T(t.second).c_str());
    SetHeaders();
    RedrawWindow(hList, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    int p = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    SendMessageW(hParts, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Keep existing parts", L"Stock parts", L"Sport parts", L"Race parts"})
        SendMessageW(hParts, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hParts, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"Parts", 0), 0), 3) : p, 0);
    p = (int)SendMessageW(hColor, CB_GETCURSEL, 0, 0);
    SendMessageW(hColor, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(hColor, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(hColor, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"Color", 0), 0), game::COLOR_CHOICES - 1) : p,
                 0);
    p = (int)SendMessageW(hNewColor, CB_GETCURSEL, 0, 0);
    SendMessageW(hNewColor, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(hNewColor, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(hNewColor, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"SpawnColor", 0), 0), game::COLOR_CHOICES - 1) : p, 0);
    p = (int)SendMessageW(hRange, CB_GETCURSEL, 0, 0);
    SendMessageW(hRange, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t :
         {L"Blue range (great interest)", L"Green range (good interest)", L"Yellow range (moderate interest)",
          L"Red range (little interest)", L"Own price", L"Keep the price (when changing an ad)"})
        SendMessageW(hRange, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hRange, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"SaleRange", 1), 0), 5) : p, 0);
    p = (int)SendMessageW(hFilter, CB_GETCURSEL, 0, 0);
    SendMessageW(hFilter, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : FILTERS)
        SendMessageW(hFilter, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hFilter, CB_SETCURSEL, std::max(p, 0), 0);
    SendMessageW(hSearch, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)T(L"Search \u2026").c_str());
    p = (int)SendMessageW(hShowBy, CB_GETCURSEL, 0, 0);
    SendMessageW(hShowBy, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Highest value", L"Lowest value", L"Highest price in the ad", L"Best condition",
                             L"Newest model year", L"Lowest mileage"})
        SendMessageW(hShowBy, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hShowBy, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"ShowroomOrder", 0), 0), game::SHOW_ORDERS - 1) : p, 0);
    p = (int)SendMessageW(hShowColor, CB_GETCURSEL, 0, 0);
    SendMessageW(hShowColor, CB_RESETCONTENT, 0, 0);
    SendMessageW(hShowColor, CB_ADDSTRING, 0, (LPARAM)T(L"Any").c_str());
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(hShowColor, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(hShowColor, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"ShowroomColor", 0), 0), (int)game::COLOR_CHOICES) : p, 0);
    if (p < 0)
        g_showModel = IniStr(L"ShowroomModel");
    FillShowModels();
    p = (int)SendMessageW(hNewKind, CB_GETCURSEL, 0, 0);
    SendMessageW(hNewKind, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : KIND_NAMES)
        SendMessageW(hNewKind, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hNewKind, CB_SETCURSEL, std::max(p, 0), 0);
    ItemHeaders();
    FillItems();
    FillNewItems();
    SendMessageW(hItemSearch, 0x1501, TRUE, (LPARAM)T(L"Search \u2026").c_str());
    SendMessageW(hLang, CB_RESETCONTENT, 0, 0);
    SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)T(L"As in game").c_str());
    for (auto& l : LANGS)
        SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)l.name);
    SendMessageW(hLang, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0);
    if (f < 0)
        f = std::min(std::max(IniInt(L"Negotiation", 0), 0), 6);
    SendMessageW(hTalk, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* x : {L"", L"1.5", L"2", L"3", L"5", L"10"})
        SendMessageW(hTalk, CB_ADDSTRING, 0, (LPARAM)(*x ? T(L"Range \u00D7 {0}", {x}) : T(L"As in game")).c_str());
    SendMessageW(hTalk, CB_ADDSTRING, 0, (LPARAM)T(L"Every price is accepted").c_str());
    SendMessageW(hTalk, CB_SETCURSEL, f, 0);
    f = (int)SendMessageW(hHaggle, CB_GETCURSEL, 0, 0);
    if (f < 0)
        f = std::min(std::max(IniInt(L"SellHaggling", 0), 0), 3);
    SendMessageW(hHaggle, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* x :
         {L"Get the best price", L"Accept the first offer", L"I negotiate myself", L"Enforce the ad price"})
        SendMessageW(hHaggle, CB_ADDSTRING, 0, (LPARAM)T(x).c_str());
    SendMessageW(hHaggle, CB_SETCURSEL, f, 0);
    ShowSellHint();
    ShowBalance();
    g_result.clear();
    if (g_content) {
        Layout();
        RedrawHeads();
    }
}

// ---------------------------------------------------------------- Jobs
static void BarLayout();
static void ShowActivity();

static void Busy(bool b) {
    g_busy = b;
    EnableWindow(GetDlgItem(g_content, ID_RELOAD), !b);
    ShowWindow(hCancel, b ? SW_SHOW : SW_HIDE);
    ShowWindow(hBar, b ? SW_SHOW : SW_HIDE);
    BarLayout();
}

static std::wstring JobName(const Job& j) {
    if (j.spawn)
        return T(L"Spawn a vehicle");
    if (j.sale)
        return T(j.automatic           ? L"Sale queue"
                 : j.mode == SALE_NEW  ? L"Put up for sale"
                 : j.mode == SALE_EDIT ? L"Change ad"
                                       : L"Take off sale");
    if (j.zone >= 0)
        return T(L"Teleport") + L": " + ZoneName(j.zone);
    if (j.color >= 0)
        return T(L"Change color") + L": " + T(game::COLORS[j.color].name);
    return T(j.repair ? L"Care and repair" : L"Take photos");
}

static std::wstring JobCars(const Job& j) {
    if (j.spawn)
        return std::wstring(game::MODELS[j.model].brand) + L" " + game::MODELS[j.model].name;
    return j.ids.size() == 1 ? NameById(j.ids[0]) : T(L"{0} vehicles", {std::to_wstring(j.ids.size())});
}

enum Target { TICKED, ALL, CURRENT };

// Fills ids with the vehicles chosen under "Apply to". For all vehicles, question gets the number and asks first.
static bool Collect(std::vector<std::wstring>& ids, std::function<std::wstring(size_t)> question, bool ads = false) {
    auto fits = [&](const game::Car& c) { return ads ? HasAd(c) : Editable(c); };
    std::set<std::wstring> sel = Chosen();
    if (!Refresh(true))
        return false;
    if (g_scope == CURRENT) {
        if (g_lastId.empty()) {
            Status(T(L"No vehicle known yet. Get into the vehicle once while the trainer is running."));
            return false;
        }
        const game::Car* car = nullptr;
        for (auto& c : g_snap.cars)
            if (c.id == g_lastId)
                car = &c;
        if (!car) {
            Status(T(L"The last vehicle no longer exists in this save."));
            return false;
        }
        if (ads && car->lock == game::L_FREE) {
            Status(T(L"None of the chosen vehicles is for sale."));
            return false;
        }
        if (!fits(*car)) {
            Status(T(L"This vehicle is not touched: ") + T(game::W(game::LockText(car->lock))));
            return false;
        }
        ids.push_back(g_lastId);
    } else
        for (auto& c : g_snap.cars)
            if (fits(c) && (g_scope == ALL ? !c.service : sel.count(c.id) > 0))
                ids.push_back(c.id);
    if (ids.empty() && (ads || (g_scope == TICKED && !sel.empty()))) {
        Status(T(
            ads ? L"None of the chosen vehicles is for sale."
                : L"The ticked vehicles are for sale or waiting for it and are not touched. Change or remove their ads under \u00ABPut up for sale\u00BB."));
        return false;
    }
    if (ids.empty()) {
        Status(T(g_scope == ALL ? L"No editable vehicle found." : L"Tick at least one vehicle on the left."));
        return false;
    }
    if (g_scope == ALL) {  // a running job goes on meanwhile
        int a =
            MessageBoxW(g_wnd, question(ids.size()).c_str(), T(L"All vehicles").c_str(), MB_OKCANCEL | MB_ICONQUESTION);
        RedrawWindow(g_content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        if (a != IDOK)
            return false;
    }
    return true;
}

static void Run(const Job& j, bool follows) {  // follows: comes right after another job
    g_now = j;
    g_queue.assign(j.ids.begin(), j.ids.end());
    g_photos.clear();
    g_autoText.clear();
    g_saleId.clear();
    g_spawnId.clear();
    g_zone = j.zone;
    g_color = j.color;
    g_photo = j.photo;
    g_repair = j.repair;
    g_opt = j.opt;
    g_sale = j.sale;
    g_saleAuto = j.automatic;
    g_saleMode = j.mode;
    g_saleOpt = j.ad;
    g_salePark = j.park;
    g_salePhotos = j.photos;
    g_spawn = j.spawn;
    g_spawnModel = j.model;
    g_spawnColor = j.newColor;
    g_spawnZone = j.newZone;
    g_shooting = g_saleStop = g_areaReady = false;
    g_shots = g_noShots = 0;
    if (j.spawn)
        Log("Spawn: %ls %ls, color %d, area %d", game::MODELS[j.model].brand, game::MODELS[j.model].name, j.newColor,
            j.newZone);
    else if (j.automatic)
        Log("Sale queue: %d waiting", (int)g_places.size());
    else if (j.sale)
        Log("Sale: %d vehicles, mode %d, range %d", (int)j.ids.size(), j.mode, j.ad.range);
    else if (j.zone >= 0)
        Log("Teleport: %d vehicles to area %d", (int)j.ids.size(), j.zone);
    else if (j.color >= 0)
        Log("Paint: %d vehicles, color %d", (int)j.ids.size(), j.color);
    else
        Log("Start: %d vehicles, photos %d, parts mode %d, wash %d body %d repair %d plates %d fuel %d mileage %d",
            (int)j.ids.size(), j.photo, j.opt.parts, j.opt.wash, j.opt.body, j.opt.repair, j.opt.plates, j.opt.fuel,
            j.opt.mileage);
    g_total = (int)j.ids.size();
    g_changed = g_skipped = g_failed = g_queued = 0;
    g_valueChange = 0;
    if (follows)
        for (auto& id : j.ids)
            g_result.erase(id);
    else if (!j.automatic)
        g_result.clear();  // the sale queue leaves the results of the last job in the table
    SendMessageW(hBar, PBM_SETRANGE32, 0, j.spawn ? 3 : g_total * (1 + (j.photo && !j.sale)));
    SendMessageW(hBar, PBM_SETPOS, 0, 0);
    g_job = std::set<std::wstring>(j.ids.begin(), j.ids.end());
    if (j.automatic)
        Untick(j.ids);
    else
        Fill(Checked());
    Busy(true);
    KillTimer(g_wnd, TM_AFTER);
    SetTimer(g_wnd, TM_STEP, 50, nullptr);
}

static void Submit(Job j) {  // starts the job, or lines it up behind the others
    j.n = ++g_planNo;
    if (!j.spawn)
        Untick(j.ids);
    if (!g_busy && g_plans.empty()) {
        Run(j, false);
        return;
    }
    g_plans.push_back(j);
    Status(T(L"Lined up: {0}, {1}.", {JobName(j), JobCars(j)}));
    ShowActivity();
}

static void NextJob() {
    if (g_busy || g_plans.empty() || g_closing)
        return;
    Job j = g_plans.front();
    g_plans.pop_front();
    Run(j, true);
}

static void StartRepair() {
    Job j;
    game::Options& o = j.opt;
    int mode = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    o.parts = mode < 0 ? 0 : mode;
    o.wash = IsOn(hWash);
    o.body = IsOn(hBody);
    o.repair = IsOn(hRepair);
    o.plates = IsOn(hPlates);
    o.fuel = IsOn(hFuel);
    o.mileage = IsOn(hKm);
    bool photo = IsOn(hPhoto),
         repair = o.wash || o.body || o.repair || o.plates || o.fuel || o.mileage || o.parts != game::PARTS_KEEP;
    if (!photo && !repair) {
        Status(T(L"Choose at least one thing to do."));
        return;
    }
    if (o.parts >= game::PARTS_SPORT && !g_snap.dlc) {
        Status(T(L"Sport and race parts belong to the tuning DLC, which is not active here."));
        return;
    }
    if (!Collect(j.ids, [&](size_t n) {
            std::wstring t = T(
                L"Edit {0} vehicles?\n\nVehicles that are for sale are not touched. Tow truck and tow transporter are left out.",
                {std::to_wstring(n)});
            if (o.parts != game::PARTS_KEEP)
                t += T(L"\nInstalled parts are replaced and not returned to storage.");
            if (o.mileage)
                t += T(L"\nThe mileage is set to 0.");
            if (photo)
                t += T(L"\nPhotos take a few seconds per vehicle and replace the old ones.");
            return t;
        }))
        return;
    j.photo = photo;
    j.repair = repair;
    Submit(j);
}

static void StartTeleport() {
    Job j;
    int i = (int)SendMessageW(hZone, CB_GETCURSEL, 0, 0);
    j.zone = i >= 0 && i < (int)g_zones.size() ? g_zones[i] : 0;
    if (!Collect(j.ids, [&](size_t n) {
            return T(L"Teleport {0} vehicles to \u00AB{1}\u00BB?", {std::to_wstring(n), ZoneName(j.zone)});
        }))
        return;
    if (j.zone == game::ZONE_POSITION && j.ids.size() > 1) {
        Status(T(L"Only one vehicle fits at your position. Tick just one."));
        return;
    }
    Submit(j);
}

static void StartPaint() {
    Job j;
    j.color = (int)SendMessageW(hColor, CB_GETCURSEL, 0, 0);
    if (j.color < 0)
        return;
    if (Collect(j.ids, [&](size_t n) {
            return T(L"Paint {0} vehicles {1}?", {std::to_wstring(n), T(game::COLORS[j.color].name)});
        }))
        Submit(j);
}

static void StartSale(int mode) {
    int range = (int)SendMessageW(hRange, CB_GETCURSEL, 0, 0);
    if (range < 0)
        return;
    Job j;
    j.sale = true;
    j.mode = mode;
    j.ad.range = range;
    wchar_t own[16] = L"";
    GetWindowTextW(hPrice, own, 16);
    j.ad.own = _wtof(own);
    if (mode != SALE_REMOVE && range == game::PRICE_OWN && j.ad.own < 1) {
        Status(T(L"Enter a price first"));
        SetFocus(hPrice);
        return;
    }
    if (mode == SALE_NEW && range == game::PRICE_KEEP) {
        Status(T(L"A new ad needs a price"));
        return;
    }
    j.ad.fixed = IsOn(hFixed);
    j.ad.leasing = IsOn(hLeasing);
    j.ad.online = IsOn(hOnline);
    j.ad.warranty = IsOn(hWarranty);
    j.park = IsOn(hSalePark);
    j.photos = IsOn(hSalePhotos);
    if (Collect(
            j.ids,
            [&](size_t n) {
                return T(mode == SALE_NEW    ? L"Put {0} vehicles up for sale?"
                         : mode == SALE_EDIT ? L"Change the ads of {0} vehicles?"
                                             : L"Take {0} vehicles off sale?",
                         {std::to_wstring(n)});
            },
            mode != SALE_NEW))
        Submit(j);
}

static void StartQueued(const std::wstring& id) {
    Waiting* w = FindWaiting(id);
    if (g_busy || !g_plans.empty() || !w)
        return;
    Job j;
    j.sale = j.automatic = j.park = true;
    j.mode = SALE_NEW;
    j.ad = w->opt;
    j.photos = w->photos;
    j.ids = {id};
    Run(j, false);
}

// Fills the options with those of one existing ad, like "edit" on the computer
static void SaveSettings();

static void LoadAd() {
    const game::Car* car = nullptr;
    int n = 0;
    std::set<std::wstring> sel = Chosen();
    for (auto& c : g_snap.cars)
        if (c.lock == game::L_FOR_SALE && (g_scope == CURRENT ? c.id == g_lastId : sel.count(c.id) > 0)) {
            car = &c;
            n++;
        }
    if (n != 1) {
        Status(T(L"Choose exactly one vehicle that is for sale."));
        return;
    }

    const struct {
        HWND h;
        bool on;
    } set[] = {
        {hFixed, car->adFixed}, {hLeasing, car->adLeasing}, {hOnline, car->adOnline}, {hWarranty, car->adWarranty}};

    for (auto& x : set)
        SendMessageW(x.h, BM_SETCHECK, x.on ? BST_CHECKED : BST_UNCHECKED, 0);
    SetWindowTextW(hPrice, std::to_wstring((int64_t)car->offer).c_str());
    SendMessageW(hRange, CB_SETCURSEL, game::PRICE_OWN, 0);
    IniSet(L"SaleRange", std::to_wstring((int)game::PRICE_OWN));
    SaveSettings();
    Layout();
    Status(T(L"Ad of {0} loaded: {1} $. Change it and click \u00ABChange ad\u00BB.", {car->name, Num(car->offer)}));
}

static void StartSpawn() {
    Job j;
    j.model = SpawnModel();
    int i = (int)SendMessageW(hNewZone, CB_GETCURSEL, 0, 0);
    if (j.model < 0)
        return;
    j.spawn = 1;
    j.newColor = (int)SendMessageW(hNewColor, CB_GETCURSEL, 0, 0);
    j.newZone = i >= 0 && i < (int)g_newZones.size() ? g_newZones[i] : 0;
    Submit(j);
}

static std::wstring FirstProblem(const wchar_t* prefix) {
    std::wstring p = T(prefix);
    for (auto& r : g_result)
        if (size_t at = r.second.find(p);
            at != r.second.npos && std::find(g_now.ids.begin(), g_now.ids.end(), r.first) != g_now.ids.end()) {
            std::wstring s = L" " + NameById(r.first) + L": " + r.second.substr(at + p.size());
            return s.back() == L'.' ? s : s + L".";
        }
    return L"";
}

static void Finish(const wchar_t* head) {
    if (g_spawn == 2 && !g_spawnId.empty()) {
        Status(T(L"The vehicle is already there. It is only being finished \u2026"));
        return;
    }
    if (g_shooting) {
        g_saleStop = true;
        g_queue.clear();
        g_photos.clear();
        Status(T(L"Cancelled. The current pictures are finished first \u2026"));
        return;
    }
    if (!g_saleAuto)
        g_resultAt = GetTickCount() | 1;
    g_queueAt = GetTickCount();  // time for everything else before the queue goes on
    if (g_zone >= 0 || g_sale || g_spawn)
        RunOnMain([] { game::ReleaseAreaLater(); }, 2000);
    KillTimer(g_wnd, TM_STEP);
    g_queue.clear();
    Busy(false);
    if (!g_plans.empty())
        SetTimer(g_wnd, TM_NEXT, 50, nullptr);
    ReleaseAll();
    Refresh(true);
    std::wstring shots =
        g_photo ? L" " + T(L"Photos: {0} vehicles, {1} not.", {std::to_wstring(g_shots), std::to_wstring(g_noShots)}) +
                      (g_noShots ? FirstProblem(L"no photos: ") : L"")
                : L"";
    bool repaired = g_repair;
    g_photo = false;
    g_photos.clear();
    if (g_spawn) {
        g_spawn = 0;
        Status(T(head));
        SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
        return;
    }
    if (g_saleAuto) {
        if (!g_saleId.empty() && !g_paused) {
            g_autoText = T(L"{0} stays in the sale queue: ", {NameById(g_saleId)}) + T(head);
            Postpone(g_saleId, T(head));
        }
        g_sale = g_saleAuto = false;
        g_saleId.clear();
        Report(g_paused ? T(L"The sale queue is paused.") : g_autoText);
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_sale) {
        g_sale = false;
        g_saleId.clear();
        Report(T(g_saleMode == SALE_NEW    ? L"{0}: {1} vehicles put up for sale, {2} not."
                 : g_saleMode == SALE_EDIT ? L"{0}: {1} ads changed, {2} not."
                                           : L"{0}: {1} vehicles taken off sale, {2} not.",
                 {T(head), std::to_wstring(g_changed), std::to_wstring(g_failed)}) +
               (g_queued ? L" " + T(L"Waiting for a free space: {0}.", {std::to_wstring(g_queued)}) : L"") +
               FirstProblem(g_saleMode == SALE_NEW ? L"not for sale: " : L"failed: "));
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_color >= 0) {
        Report(T(L"{0}: {1} vehicles painted {2}, {3} already had this color, {4} not possible.",
                 {T(head), std::to_wstring(g_changed), T(game::COLORS[g_color].name), std::to_wstring(g_skipped),
                  std::to_wstring(g_failed)}) +
               FirstProblem(L"not painted: "));
        g_color = -1;
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_zone < 0 && !repaired) {
        Report(T(head) + L"." + shots);
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_zone >= 0) {
        Report(T(L"{0}: {1} vehicles teleported, {2} not moved.",
                 {T(head), std::to_wstring(g_changed), std::to_wstring(g_failed + g_skipped)}) +
               FirstProblem(L"not moved: "));
        g_zone = -1;
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    Report(T(L"{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}.",
             {T(head), std::to_wstring(g_changed), std::to_wstring(g_skipped), std::to_wstring(g_failed),
              Signed(g_valueChange)}) +
           (shots.empty() ? L" " + T(L"The game updates the paint after a few seconds.") : shots));
    SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
}

static std::wstring ResultText(const game::Result& r) {
    using R = game::Result;
    if (r.kind == R::LOCKED)
        return T(game::W(game::LockText(r.lock)));
    if (r.kind == R::FAILED)
        return T(L"failed: ") + game::W(r.err);
    std::wstring s =
        r.kind == R::PARTIAL ? T(L"partly done: ") + game::W(r.err) : T(r.kind == R::DONE ? L"done" : L"nothing to do");
    if (std::llround(r.after - r.before))
        s += L", " + T(L"value") + L" " + Signed(r.after - r.before);
    if (r.washLater)
        s += L", " + T(L"wash follows after driving out");
    if (r.noParts)
        s += L", " + T(L"parts not possible for this model");
    return s;
}

// One vehicle after another: take photos, park it on a sales space, post the ad - each only if needed and allowed.
static void SaleStep() {
    const wchar_t* gone = L"Cancelled, the game is not responding";
    auto next = [](int ms) { SetTimer(g_wnd, TM_STEP, ms, nullptr); };
    auto done = [&](bool ok, const std::wstring& text) {
        (ok ? g_changed : g_failed)++;
        if (g_saleAuto) {
            g_autoText = ok ? T(L"Put up for sale from the queue: {0}.", {NameById(g_saleId)})
                            : T(L"{0} stays in the sale queue: ", {NameById(g_saleId)}) + text;
            if (ok)
                Unqueue(g_saleId);
            else
                Postpone(g_saleId, text);
        } else if (!ok)
            g_result[g_saleId] = T(g_saleMode == SALE_NEW ? L"not for sale: " : L"failed: ") + text;
        else
            g_result.erase(g_saleId);
        ReleaseVehicle(g_saleId, ok && g_saleMode == SALE_NEW);
        g_saleId.clear();
        SendMessageW(hBar, PBM_SETPOS, g_changed + g_failed + g_queued, 0);
        next(300);
    };
    auto park = [&](const game::Result& r) {  // could not be parked: without a free space, it waits in the queue
        std::wstring why = T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        if (g_saleAuto || (r.err != "No free space in this area" && r.err != "The vehicle limit is reached")) {
            done(false, why);
            return;
        }
        Enqueue(g_saleId, g_saleOpt, g_salePhotos);
        g_queued++;
        g_result.erase(g_saleId);
        ReleaseVehicle(g_saleId, true);
        g_saleId.clear();
        SendMessageW(hBar, PBM_SETPOS, g_changed + g_failed + g_queued, 0);
        next(50);
    };
    if (g_shooting) {
        game::PhotoState st = game::PHOTO_FAILED;
        std::string err;
        int zone = g_saleFirst && !g_saleStop ? game::ZONE_FRONT : -1;
        bool parked = false;  // from the studio straight to the sales space
        if (!RunOnMain([&] { st = game::PhotoStep(err, zone, &parked); })) {
            next(1000);
            return;
        }
        if (st == game::PHOTO_BUSY) {
            next(100);
            return;
        }
        g_saleParked |= parked;
        g_shooting = false;
        g_saleSince = GetTickCount();
        if (st == game::PHOTO_FAILED) {
            done(false, T(game::W(err)));
            return;
        }
    }
    if (g_saleStop) {
        Finish(L"Cancelled");
        return;
    }
    if (g_saleId.empty()) {
        if (g_queue.empty()) {
            Finish(L"Finished");
            return;
        }
        g_saleId = g_queue.front();
        g_queue.pop_front();
        g_saleShot = g_saleFirst = g_saleParked = false;
        g_saleSince = GetTickCount();
        Log("%s [%s]", game::A(NameById(g_saleId)).c_str(), game::A(g_saleId).c_str());
        Status(T(L"Working on {0} ({1} of {2}) \u2026",
                 {NameById(g_saleId), std::to_wstring(g_total - g_queue.size()), std::to_wstring(g_total)}));
        if (Waiting* w = g_saleMode == SALE_NEW
                             ? nullptr
                             : FindWaiting(g_saleId)) {  // has no ad yet: change or remove its place in the queue
            if (g_saleMode == SALE_REMOVE)
                Unqueue(g_saleId);
            else {
                game::SaleOptions o = g_saleOpt;
                if (o.range == game::PRICE_KEEP) {
                    o.range = w->opt.range;
                    o.own = w->opt.own;
                }
                Enqueue(g_saleId, o, g_salePhotos);
                w->retry = 0;
            }
            done(true, L"");
            return;
        }
    }
    if (int wait = g_saleMode == SALE_NEW ? PaintWait(g_saleId) : 0) {
        next(wait);
        return;
    }  // repaired just before: the photos would show the old paint
    std::wstring id = g_saleId;
    game::Result r;
    game::SaleNeed need = game::SALE_OK;
    double price = 0;
    std::string err;
    if (!RunOnMain([&] {
            r = g_saleMode == SALE_REMOVE ? game::TakeOffSale(id, need)
                                          : game::PutUpForSale(id, g_saleOpt, g_saleMode == SALE_EDIT, need, price);
        })) {
        g_failed++;
        Finish(gone);
        return;
    }
    if (r.kind == game::Result::DONE) {
        if (g_saleMode == SALE_NEW)
            ShowForSale(id, price);
        done(true, L"");
        return;
    }
    std::wstring why = T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
    if (need == game::SALE_AREA) {  // far away: load the area around the office first
        if (g_areaReady) {
            done(false, why);
            return;
        }
        game::AreaState st = game::AREA_FAILED;
        if (!RunOnMain([&] { st = game::PrepareArea(game::ZONE_FRONT, err); })) {
            g_failed++;
            Finish(gone);
            return;
        }
        if (st == game::AREA_FAILED) {
            done(false, T(game::W(err)));
            return;
        }
        if (st == game::AREA_READY)
            g_areaReady = true;
        else
            Status(T(L"Loading the destination \u2026"));
        next(250);
        return;
    }
    if (need == game::SALE_PARKING) {
        if (g_saleParked || (g_saleShot && !g_saleFirst)) {  // just put there: the space needs a moment to notice it
            if (GetTickCount() - g_saleSince < 12000)
                next(500);
            else
                done(false, T(L"The game does not accept the parking position"));
            return;
        }
        if (!g_salePark) {
            done(false, why);
            return;
        }
        if (!g_areaReady) {
            game::AreaState st = game::AREA_FAILED;
            if (!RunOnMain([&] { st = game::PrepareArea(game::ZONE_FRONT, err); })) {
                g_failed++;
                Finish(gone);
                return;
            }
            if (st == game::AREA_WAIT) {
                next(250);
                return;
            }
            if (st == game::AREA_FAILED) {
                done(false, T(game::W(err)));
                return;
            }
            g_areaReady = true;
        }
        if (g_salePhotos && !g_saleShot) {  // if this is not possible from here, the photos are taken after parking
            bool begun = false;
            if (!RunOnMain([&] {
                    begun = game::PhotosFirst(id, game::ZONE_FRONT) && game::PhotoBegin(id).kind == game::Result::DONE;
                })) {
                g_failed++;
                Finish(gone);
                return;
            }
            if (begun) {
                g_saleShot = g_saleFirst = g_shooting = true;
                Status(T(L"Photographing {0} \u2026", {NameById(id)}));
                next(100);
                return;
            }
        }
        if (!RunOnMain([&] { r = game::Teleport(id, game::ZONE_FRONT); })) {
            g_failed++;
            Finish(gone);
            return;
        }
        if (r.kind != game::Result::DONE) {
            park(r);
            return;
        }
        g_saleParked = true;
        g_saleSince = GetTickCount();
        next(1500);
        return;
    }
    if (need == game::SALE_PHOTOS && g_salePhotos && !g_saleShot) {
        g_saleShot = true;
        Status(T(L"Photographing {0} \u2026", {NameById(id)}));
        if (!RunOnMain([&] { r = game::PhotoBegin(id); })) {
            g_failed++;
            Finish(gone);
            return;
        }
        if (r.kind != game::Result::DONE) {
            done(false, T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
            return;
        }
        g_shooting = true;
        next(100);
        return;
    }
    done(false, why);
}

static void SpawnStep() {
    std::wstring name = std::wstring(game::MODELS[g_spawnModel].brand) + L" " + game::MODELS[g_spawnModel].name;
    std::string err;
    auto done = [](const std::wstring& text) {
        g_spawnId.clear();
        Finish(L"Finished");
        Report(text);
    };
    auto failed = [&](const std::string& e) { done(T(L"{0} was not created: ", {name}) + T(game::W(e))); };
    if (g_spawn == 1 && !g_areaReady) {
        game::AreaState st = game::AREA_FAILED;
        int zone = g_spawnZone;
        if (!RunOnMain([&] { st = game::PrepareArea(zone, err); })) {
            failed("The game is not responding");
            return;
        }
        if (st == game::AREA_WAIT) {
            Status(T(L"Loading the destination \u2026"));
            SetTimer(g_wnd, TM_STEP, 250, nullptr);
            return;
        }
        if (st == game::AREA_FAILED) {
            failed(err);
            return;
        }
        g_areaReady = true;
        SendMessageW(hBar, PBM_SETPOS, 1, 0);
        Status(T(L"Creating {0} \u2026", {name}));
        SetTimer(g_wnd, TM_STEP, 10, nullptr);
        return;
    }
    if (g_spawn == 1) {
        static std::wstring id;
        static std::string why;
        static bool ok;
        id.clear();
        why.clear();
        ok = false;  // the game may need longer than we wait
        int m = g_spawnModel, c = g_spawnColor, z = g_spawnZone;
        if (!RunOnMain([m, c, z] { ok = game::Spawn(m, c, z, id, why); }, 60000)) {
            failed("The game is not responding");
            return;
        }
        if (!ok) {
            failed(why);
            return;
        }
        g_spawnId = id;
        g_spawn = 2;
        SendMessageW(hBar, PBM_SETPOS, 2, 0);
        SetTimer(g_wnd, TM_STEP, 4000, nullptr);
        return;  // until the game has set up the paint
    }
    game::Result r;
    std::wstring id = g_spawnId;
    if (!RunOnMain([&] { r = game::FinishSpawn(id); })) {
        done(T(L"{0} was created, but the game is not responding right now.", {name}));
        return;
    }
    bool ok = r.kind == game::Result::DONE || r.kind == game::Result::UNCHANGED;
    if (ok)
        done(T(L"{0} is ready: {1}.", {name, ZoneName(g_spawnZone)}));
    else
        done(T(L"{0} was created, but not finished: ", {name}) +
             T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
}

static std::wstring g_shot;  // vehicle being photographed

static void Step() {
    KillTimer(g_wnd, TM_STEP);
    if (g_spawn) {
        SpawnStep();
        return;
    }
    if (g_sale) {
        SaleStep();
        return;
    }
    std::wstring& shot = g_shot;
    auto photoResult = [&](bool ok, const std::wstring& why) {
        (ok ? g_shots : g_noShots)++;
        g_shooting = false;
        std::wstring& text = g_result[shot];
        text += (text.empty() ? L"" : L", ") + (ok ? T(L"photographed") : T(L"no photos: ") + why);
        ReleaseVehicle(shot);
        SendMessageW(hBar, PBM_SETPOS, g_total + g_shots + g_noShots, 0);
        SetTimer(g_wnd, TM_STEP, 300, nullptr);
    };
    if (g_shooting) {
        game::PhotoState st = game::PHOTO_FAILED;
        std::string err;
        if (!RunOnMain([&] { st = game::PhotoStep(err); })) {
            SetTimer(g_wnd, TM_STEP, 1000, nullptr);
            return;
        }
        if (st == game::PHOTO_BUSY)
            SetTimer(g_wnd, TM_STEP, 100, nullptr);
        else
            photoResult(st == game::PHOTO_DONE, T(game::W(err)));
        return;
    }
    if (g_queue.empty() && !g_photos.empty()) {
        shot = g_photos.front().first;
        int wait = (int)(g_photos.front().second - GetTickCount());
        Status(
            T(L"Photographing {0} ({1} of {2}) \u2026", {NameById(shot), std::to_wstring(g_shots + g_noShots + 1),
                                                         std::to_wstring(g_shots + g_noShots + (int)g_photos.size())}));
        if (wait > 0) {
            SetTimer(g_wnd, TM_STEP, std::min(wait, 1000), nullptr);
            return;
        }
        g_photos.pop_front();
        Log("Photo %s [%s]", game::A(NameById(shot)).c_str(), game::A(shot).c_str());
        game::Result r;
        if (!RunOnMain([&] { r = game::PhotoBegin(shot); })) {
            g_noShots++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        if (r.kind == game::Result::DONE) {
            g_shooting = true;
            SetTimer(g_wnd, TM_STEP, 100, nullptr);
        } else
            photoResult(false, T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
        return;
    }
    if (g_queue.empty()) {
        Finish(L"Finished");
        return;
    }
    if (!g_repair && g_photo) {
        for (auto& q : g_queue)
            g_photos.push_back({q, GetTickCount() + PaintWait(q)});
        g_queue.clear();
        SetTimer(g_wnd, TM_STEP, 10, nullptr);
        return;
    }
    if (g_zone >= 0 && !g_areaReady) {  // the destination may have to be loaded first
        game::AreaState st = game::AREA_FAILED;
        std::string err;
        int zone = g_zone;
        if (!RunOnMain([&] { st = game::PrepareArea(zone, err); })) {
            g_failed += (int)g_queue.size();
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        if (st == game::AREA_WAIT) {
            Status(T(L"Loading the destination \u2026"));
            SetTimer(g_wnd, TM_STEP, 250, nullptr);
            return;
        }
        if (st == game::AREA_FAILED) {
            for (auto& q : g_queue)
                g_result[q] = T(L"not moved: ") + T(game::W(err));
            g_failed += (int)g_queue.size();
            Finish(L"Finished");
            return;
        }
        g_areaReady = true;
    }
    std::wstring id = g_queue.front(), name = NameById(id);
    g_queue.pop_front();
    Status(T(L"Working on {0} ({1} of {2}) \u2026",
             {name, std::to_wstring(g_total - g_queue.size()), std::to_wstring(g_total)}));
    Log("%s [%s]", game::A(name).c_str(), game::A(id).c_str());
    game::Result r;
    if (g_zone >= 0) {
        int zone = g_zone;
        if (!RunOnMain([&] { r = game::Teleport(id, zone); })) {
            g_failed++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        static std::wstring wet;
        static DWORD since;  // repaired just before: the garage has to wait for the paint
        if (r.err == "The game is still updating the paint. Try again in a few seconds" &&
            (wet != id || GetTickCount() - since < 20000)) {
            if (wet != id) {
                wet = id;
                since = GetTickCount();
            }
            g_queue.push_front(id);
            Status(T(L"{0}: waiting for the paint \u2026", {name}));
            SetTimer(g_wnd, TM_STEP, 3000, nullptr);
            return;
        }
        wet.clear();
        bool ok = r.kind == game::Result::DONE;
        (ok ? g_changed : g_failed)++;
        if (r.kind == game::Result::UNCHANGED) {
            g_failed--;
            g_skipped++;
        }
        g_result[id] =
            r.kind == game::Result::UNCHANGED ? T(L"already there")
            : ok ? T(L"teleported")
                 : T(L"not moved: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        ReleaseVehicle(id);
        SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
        SetTimer(g_wnd, TM_STEP, 700, nullptr);
        return;
    }
    if (g_color >= 0) {
        int color = g_color;
        if (!RunOnMain([&] { r = game::Repaint(id, color); })) {
            g_failed++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        (r.kind == game::Result::DONE ? g_changed : r.kind == game::Result::UNCHANGED ? g_skipped : g_failed)++;
        if (r.kind == game::Result::DONE)
            g_painted[id] = GetTickCount();
        g_result[id] =
            r.kind == game::Result::DONE ? T(L"painted")
            : r.kind == game::Result::UNCHANGED
                ? T(L"already has this color")
                : T(L"not painted: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        ReleaseVehicle(id);
        SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
        SetTimer(g_wnd, TM_STEP, 200, nullptr);
        return;
    }
    game::Options o = g_opt;
    bool notify = g_total <= 3 && std::find(g_scoreIds.begin(), g_scoreIds.end(), id) == g_scoreIds.end();
    if (!RunOnMain([&] {
            if (notify)
                game::ScoreCheck(id, true);
            r = game::Improve(id, o);
        })) {
        g_failed++;
        Finish(L"Cancelled, the game is not responding");
        return;
    }
    g_result[id] = ResultText(r);
    if (r.kind != game::Result::LOCKED && r.kind != game::Result::UNCHANGED)
        g_painted[id] = GetTickCount();
    if (g_photo && r.kind != game::Result::LOCKED)
        g_photos.push_back(
            {id, GetTickCount() + (r.kind == game::Result::UNCHANGED ? 0 : 3000)});  // released after the photos
    else
        ReleaseVehicle(id);
    if (r.kind == game::Result::PARTIAL || r.kind == game::Result::FAILED) {
        g_failed++;
        if (!r.err.empty())
            Log("  %s", r.err.c_str());
    } else if (r.kind == game::Result::DONE || r.washLater)
        g_changed++;
    else
        g_skipped++;
    g_valueChange += r.after - r.before;
    if (notify && r.kind == game::Result::DONE)
        g_scoreIds.push_back(id);
    if (NameById(id).size() && r.kind != game::Result::LOCKED && InGarage(id))
        SetPending(id, (o.wash ? 1 : 0) | (o.body ? 2 : 0) | (o.repair ? 4 : 0));
    SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
    SetTimer(g_wnd, TM_STEP, 400, nullptr);  // give the game some air between two vehicles
}

// ---------------------------------------------------------------- Regular check: current vehicle, odometer, garage
// cars
static int Times(HWND h) {
    wchar_t t[8] = L"";
    GetWindowTextW(h, t, 8);
    return std::min(std::max(_wtoi(t), 1), 99);
}

static void ShowBalance() {
    SetWindowTextW(hBalance, (T(L"Balance: ") + (g_balance < 0 ? std::wstring(L"\u2013") : Num(g_balance))).c_str());
}

static void ChangeBalance() {
    wchar_t t[32] = L"";
    GetWindowTextW(hMoney, t, 32);
    double v = _wtof(t);
    if (!*t || v > 999999999) {
        Status(T(L"Enter an amount between 0 and 999'999'999."));
        return;
    }
    if (MessageBoxW(g_wnd,
                    T(L"Change the balance from {0} to {1}?", {g_balance < 0 ? L"?" : Num(g_balance), Num(v)}).c_str(),
                    L"Car Dealer Simulator Trainer", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    std::string err;
    bool ok = false;
    if (!RunOnMain([&] { ok = game::SetMoney(v, err); })) {
        Status(T(L"The game is not responding right now (loading?). Try again in a moment."));
        return;
    }
    Status(ok ? T(L"The balance is now {0}.", {Num(v)}) : T(game::W(err)));
}

static std::wstring DealText(const game::TimedOffer& d) {
    if (!d.found)
        return L"\u2013";
    if (!d.unlocked)
        return T(L"not unlocked");
    if (d.left <= 0)
        return T(L"about to change");
    int m = (int)(d.left / game::MINUTE);
    wchar_t t[32];
    swprintf(t, 32, L"%d:%02d", m / 60 % 24, m % 60);
    return T(d.open ? L"{0} d {1} left" : L"new in {0} d {1}", {std::to_wstring(m / 1440), t});
}

static void ShowDeals() {
    for (size_t k = 0; k < g_deals.size(); k++) {
        std::wstring s = DealText(g_deals[k]);
        wchar_t old[80] = L"";
        GetWindowTextW(hDeal[k], old, 80);
        if (s != old)
            SetWindowTextW(hDeal[k], s.c_str());
    }
}

static void ChangeDeal(int k, int what) {
    if (!what && k < (int)g_deals.size() && g_deals[k].open && !g_deals[k].busy &&
        MessageBoxW(g_wnd, T(L"{0}: replace the open offer with a new one now?", {T(DEAL_NAMES[k])}).c_str(),
                    L"Car Dealer Simulator Trainer", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    std::string err;
    bool ok = false;
    std::vector<game::TimedOffer> d;
    if (!RunOnMain([&] {
            ok = game::ChangeDeal(k, what, err);
            game::World w;
            std::string e;
            if (game::FindWorld(w, e))
                game::DealTick(w, false, d);
        })) {
        Status(T(L"The game is not responding right now (loading?). Try again in a moment."));
        return;
    }
    if (!d.empty()) {
        g_deals = d;
        ShowDeals();
    }
    if (!ok)
        Log("offer %d: %s", k, err.c_str());
    Status(T(DEAL_NAMES[k]) + L": " +
           (!ok ? T(game::W(err))
                : (what ? L"" : T(L"new offer, ")) + (k < (int)g_deals.size() ? DealText(g_deals[k]) : L"")));
}

static int g_sellMin = 90;

// An empty field keeps the last value
static int SellMinimum() {
    wchar_t t[8] = L"";
    GetWindowTextW(hSellMin, t, 8);
    int v = _wtoi(t);
    return v < 1 ? g_sellMin : std::min(v, 300);
}

static void ShowSales(const game::PollOut& r) {
    for (auto& s : r.sales) {
        std::wstring percent = s.value > 0 ? std::to_wstring((int)std::floor(100 * s.price / s.value + 0.5)) : L"?";
        Report(T(s.sold ? s.online ? L"Sold online: {0} for {1} $ ({2} % of the value)."
                                   : L"Sold on site: {0} for {1} $ ({2} % of the value)."
                        : L"Customer turned down: {1} $ for {0} ({2} % of the value).",
                 {s.name, Num(s.price), percent}));
    }
    if (r.truck.full)
        Status(T(L"The storage is full. The rest stays on the delivery truck."));
    else if (r.truck.stored)
        Report(T(L"Delivery stored: {0} items.", {std::to_wstring(r.truck.stored)}));
    if (r.truck.sold)
        Report(T(L"{0} damaged parts loaded for sale.", {std::to_wstring(r.truck.sold)}));
}

static void ShowSafes(const game::SafeOut& s) {
    static bool full;  // tell it only once
    if (s.taken) {
        Report(T(L"Safe taken into the inventory: {0}.", {s.from}));
        Refresh(true);
    }
    if (s.full && !full)
        Report(T(
            L"Not enough space for the safe from {0}: 8 slots of the inventory stay free, because the game needs them to open a safe.",
            {s.from}));
    if (s.full || s.taken)
        full = s.full;
}

// Changing the items in the inventory and in the storage; the list itself is further up.
static void ReadItems() {
    game::ItemList l;
    int where = Where();
    if (RunOnMain(
            [&] {
                game::World w;
                std::string e;
                if (game::FindWorld(w, e))
                    l = game::ReadItems(w, where);
            },
            3000)) {
        g_items = l;
        FillItems();
    }
    g_itemsAt = GetTickCount();
}

static std::vector<game::Item> ChosenItems() {
    std::vector<game::Item> r;
    for (int i = -1; (i = ListView_GetNextItem(hItems, i, LVNI_SELECTED)) >= 0 && i < (int)g_itemRows.size();)
        r.push_back(g_items.rows[g_itemRows[i]]);
    return r;
}

// In parts, so that the game does not stop for long
static bool EditInParts(std::vector<game::Item> picks, bool remove, int percent, int& done, int& failed,
                        std::string& err) {
    bool ok = true;
    int where = Where();
    auto open = [&] {
        return std::any_of(picks.begin(), picks.end(), [](const game::Item& p) { return p.count > 0; });
    };
    while (ok && open())
        if (!RunOnMain([&] { ok = game::EditItems(where, picks, remove, percent, 100, done, failed, err); })) {
            err = "The game is not responding right now (loading?). Try again in a moment";
            ok = false;
        }
    Log("items: %d %s in the %s, %d failed %s", done, remove ? "deleted" : "changed", where ? "storage" : "inventory",
        failed, err.c_str());
    return ok;
}

static bool AddInParts(const std::string& id, int number, int percent, int& done, std::string& err) {
    bool ok = true;
    int where = Where();
    for (int left = number; left > 0 && ok; left -= 50)
        if (!RunOnMain([&] { ok = game::AddItems(where, id, std::min(left, 50), percent, done, err); })) {
            err = "The game is not responding right now (loading?). Try again in a moment";
            ok = false;
        }
    Log("items: %s: %d of %d added to the %s %s", id.c_str(), done, number, where ? "storage" : "inventory",
        err.c_str());
    return ok;
}

static void ItemsChanged(const std::wstring& what, int failed, const std::string& err) {
    RunOnMain([] { game::RefreshItemWindows(); }, 3000);
    ReadItems();
    std::wstring t = what;
    if (failed)
        t += L" " + T(L"Not possible: {0}.", {std::to_wstring(failed)});
    if (!err.empty())
        t += (t.empty() ? L"" : L" ") + T(game::W(err.c_str())) + L".";
    Status(t);
}

static void SetItemCondition(const std::vector<game::Item>& rows, int percent) {
    std::vector<game::Item> picks;
    for (auto& r : rows)
        if (r.percent != percent)
            picks.push_back(r);
    if (picks.empty())
        return;
    int done = 0, failed = 0;
    std::string err;
    EditInParts(picks, false, percent, done, failed, err);
    ItemsChanged(T(L"Condition changed: {0} items.", {std::to_wstring(done)}), failed, err);
}

static void DeleteItems(const std::vector<game::Item>& rows) {
    int all = 0;
    for (auto& r : rows)
        all += r.count;
    if (!all)
        return;
    if (all > 1) {
        std::wstring q = rows.size() == 1 ? T(L"Delete {0} x {1}?", {std::to_wstring(all), rows[0].name})
                                          : T(L"Delete {0} items from {1} rows?",
                                              {std::to_wstring(all), std::to_wstring(rows.size())});
        int a = MessageBoxW(g_wnd, (q + L"\n" + T(L"This cannot be undone without loading a save.")).c_str(),
                            L"Car Dealer Simulator Trainer", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (a != IDYES)
            return;
    }
    int done = 0, failed = 0;
    std::string err;
    EditInParts(rows, true, 0, done, failed, err);
    ItemsChanged(T(L"Items deleted: {0}.", {std::to_wstring(done)}), failed, err);
}

static void SetItemNumber(const std::vector<game::Item>& rows,
                          int number) {  // adds or deletes until every row has this number
    int added = 0, gone = 0, failed = 0;
    std::string err;
    std::vector<game::Item> less;
    for (auto r : rows)
        if (r.count > number) {
            r.count -= number;
            less.push_back(r);
        }
    bool ok = less.empty() || EditInParts(less, true, 0, gone, failed, err);
    for (auto& r : rows)
        if (ok && r.count < number)
            ok = AddInParts(r.id, number - r.count, r.percent, added, err);
    if (less.empty() && !added && err.empty())
        return;
    std::wstring t = added ? T(L"Items added: {0}.", {std::to_wstring(added)}) : L"";
    if (gone)
        t += (t.empty() ? L"" : L" ") + T(L"Items deleted: {0}.", {std::to_wstring(gone)});
    ItemsChanged(t, failed, err);
}

// Editing in the table: a click on the condition or the number opens a field over the cell. Enter or a click elsewhere
// takes the value over, Esc does not. If several rows are selected, it applies to all of them.
static int g_cellColumn, g_cellRow;
static std::vector<game::Item> g_cellRows;

static void CloseCell(bool take) {
    if (!hCell)
        return;
    HWND h = hCell;
    wchar_t t[8] = L"";
    GetWindowTextW(h, t, 8);
    hCell = nullptr;
    DestroyWindow(h);
    ListView_RedrawItems(hItems, g_cellRow, g_cellRow);
    if (!take || !*t)
        return;
    if (g_cellColumn == COL_CONDITION)
        SetItemCondition(g_cellRows, std::min(_wtoi(t), 100));
    else
        SetItemNumber(g_cellRows, _wtoi(t));
}

static LRESULT CALLBACK CellProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_NCDESTROY)
        pRemoveWindowSubclass(h, CellProc, id);
    if (m == WM_GETDLGCODE)
        return DLGC_WANTALLKEYS | pDefSubclassProc(h, m, wp, lp);
    if (m == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) {
        HWND list = hItems;
        PostMessageW(list, WM_APP + 1, wp != VK_ESCAPE, 0);
        return 0;
    }
    if (m == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB))
        return 0;
    if (m == WM_KILLFOCUS && h == hCell)
        PostMessageW(hItems, WM_APP + 1, 1, 0);
    return pDefSubclassProc(h, m, wp, lp);
}

static RECT CellRect(int row, int column) {
    RECT r{};
    if (column)
        ListView_GetSubItemRect(hItems, row, column, LVIR_BOUNDS, &r);
    else
        ListView_GetItemRect(hItems, row, &r, LVIR_LABEL);
    InflateRect(&r, -S(column == COL_DELETE ? 6 : 8), -S(2));
    return r;
}

static void OpenCell(int row, int column) {
    g_cellRows = ChosenItems();
    if (g_cellRows.empty() || row >= (int)g_itemRows.size())
        return;
    auto& r = g_items.rows[g_itemRows[row]];
    RECT c = CellRect(row, column);
    g_cellColumn = column;
    g_cellRow = row;
    int middle = (c.top + c.bottom) / 2;
    InflateRect(&c, -S(4), 0);
    c.top = middle - S(9);
    c.bottom = middle + S(9);
    HWND h = CreateWindowExW(0, L"EDIT", std::to_wstring(column == COL_CONDITION ? r.percent : r.count).c_str(),
                             WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL, c.left, c.top,
                             c.right - c.left, c.bottom - c.top, hItems, nullptr, g_self, nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_font, FALSE);
    SendMessageW(h, EM_SETLIMITTEXT, column == COL_CONDITION ? 3 : 4, 0);
    pSetWindowSubclass(h, CellProc, 4, 0);
    hCell = h;
    SetFocus(h);
    SendMessageW(h, EM_SETSEL, 0, -1);
    ListView_RedrawItems(hItems, row, row);
}

static LRESULT CALLBACK ItemsProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_NCDESTROY)
        pRemoveWindowSubclass(h, ItemsProc, id);
    if (m == WM_APP + 1) {
        CloseCell(wp != 0);
        return 0;
    }
    if (hCell && (m == WM_VSCROLL || m == WM_HSCROLL || m == WM_MOUSEWHEEL))
        CloseCell(true);
    if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) {
        if (hCell)
            CloseCell(true);
        LVHITTESTINFO t{};
        t.pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
        ListView_SubItemHitTest(h, &t);
        int row = t.iItem, col = t.iSubItem;
        if (row >= 0 && !(wp & (MK_CONTROL | MK_SHIFT)) &&
            (col == COL_CONDITION || col == COL_NUMBER || col == COL_DELETE)) {
            SetFocus(h);
            if (!ListView_GetItemState(h, row, LVIS_SELECTED)) {
                ListView_SetItemState(h, -1, 0, LVIS_SELECTED);
                ListView_SetItemState(h, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                ListView_SetSelectionMark(h, row);
            }
            if (col == COL_DELETE)
                DeleteItems(ChosenItems());
            else
                OpenCell(row, col);
            return 0;
        }
    }
    if (m == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && (HWND)wp == h) {
        LVHITTESTINFO t{};
        GetCursorPos(&t.pt);
        ScreenToClient(h, &t.pt);
        ListView_SubItemHitTest(h, &t);
        if (t.iItem >= 0 && (t.iSubItem == COL_CONDITION || t.iSubItem == COL_NUMBER || t.iSubItem == COL_DELETE)) {
            SetCursor(LoadCursorW(nullptr, t.iSubItem == COL_DELETE ? IDC_HAND : IDC_IBEAM));
            return TRUE;
        }
    }
    return pDefSubclassProc(h, m, wp, lp);
}

static LRESULT
DrawItemCell(NMLVCUSTOMDRAW* d) {  // the cells that can be edited look like fields, the last one is a button
    int row = (int)d->nmcd.dwItemSpec, col = d->iSubItem;
    HDC dc = d->nmcd.hdc;
    if (row >= (int)g_itemRows.size())
        return CDRF_DODEFAULT;
    RECT all;
    ListView_GetSubItemRect(hItems, row, col, LVIR_BOUNDS, &all);
    RECT c = CellRect(row, col);
    bool chosen = ListView_GetItemState(hItems, row, LVIS_SELECTED);
    HBRUSH back = CreateSolidBrush(chosen ? C_DOWN : row % 2 ? C_ROW : C_CARD);
    FillRect(dc, &all, back);
    DeleteObject(back);
    HPEN pen = CreatePen(PS_SOLID, 1, hCell && row == g_cellRow && col == g_cellColumn ? C_ACCENT : RGB(200, 205, 212));
    HBRUSH br = CreateSolidBrush(C_CARD);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
    RoundRect(dc, c.left, c.top, c.right, c.bottom, S(6), S(6));
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
    DeleteObject(br);
    auto& r = g_items.rows[g_itemRows[row]];
    std::wstring t = col == COL_DELETE      ? T(L"Delete")
                     : col == COL_CONDITION ? std::to_wstring(r.percent) + L" %"
                                            : std::to_wstring(r.count);
    HGDIOBJ of = SelectObject(dc, g_font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, col == COL_DELETE ? RGB(180, 40, 40) : C_TEXT);
    DrawTextW(dc, t.c_str(), -1, &c, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, of);
    return CDRF_SKIPDEFAULT;
}

static void ActWidths(int w, int log) {
    int rest = w - GetSystemMetrics(SM_CXVSCROLL) - S(4), a = rest * 32 / 100, b = rest * 25 / 100;
    int to[3] = {a, b, rest - a - b};
    for (int i = 0; i < 3; i++)
        if (ListView_GetColumnWidth(hActs, i) != to[i])
            ListView_SetColumnWidth(hActs, i, to[i]);
    int t = std::max(S(100), log - S(58) - GetSystemMetrics(SM_CXVSCROLL) - S(4));
    if (ListView_GetColumnWidth(hLog, 1) != t)
        ListView_SetColumnWidth(hLog, 1, t);
}

static void ItemWidths(int w) {  // the name gets the remaining width
    const int fixed[ITEM_COLUMNS] = {0, 170, 110, 110, 100, 110};
    int rest = w - GetSystemMetrics(SM_CXVSCROLL) - S(4);
    for (int i = 1; i < ITEM_COLUMNS; i++) {
        rest -= S(fixed[i]);
        if (ListView_GetColumnWidth(hItems, i) != S(fixed[i]))
            ListView_SetColumnWidth(hItems, i, S(fixed[i]));
    }
    if (ListView_GetColumnWidth(hItems, 0) != std::max(rest, S(160)))
        ListView_SetColumnWidth(hItems, 0, std::max(rest, S(160)));
}

static void ChooseWhere(int k) {
    CloseCell(false);
    g_where = k;
    IniSet(L"ItemsIn", std::to_wstring(k));
    ListView_SetItemState(hItems, -1, 0, LVIS_SELECTED);
    ReadItems();
    for (int i = 0; i < 2; i++)
        InvalidateRect(GetDlgItem(g_content, ID_WHERE + i), nullptr, FALSE);
}

static void AddItem() {
    int at = (int)SendMessageW(hNewItem, CB_GETCURSEL, 0, 0),
        i = at < 0 ? -1 : (int)SendMessageW(hNewItem, CB_GETITEMDATA, at, 0), number = Field(hNewNum, 1, 1, 999),
        percent = Field(hNewCond, 100, 0, 100), done = 0;
    if (i < 0 || i >= (int)g_catalog.size())
        return;
    std::string err;
    AddInParts(g_catalog[i].id, number, percent, done, err);
    ItemsChanged(done ? T(L"{0} x {1} added.", {std::to_wstring(done), g_catalog[i].name}) : L"", 0, err);
}

static void SaveSettings();

static void Poll() {
    DWORD now = GetTickCount();
    if ((int)(now - g_nextPoll) < 0)
        return;
    std::set<std::wstring> hands = g_own;
    hands.insert(g_job.begin(), g_job.end());
    for (auto& p : g_plans)
        hands.insert(p.ids.begin(), p.ids.end());  // the automatic functions leave these vehicles alone
    game::PollIn in;
    in.odometer = IsOn(hOdo);
    for (auto& p : g_pending)
        in.pending.push_back(p.first);
    int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0);
    in.factor = f >= 0 && f < 7 ? FACTORS[f] : 1;
    in.buying = IsOn(hBuying);
    in.selling = IsOn(hSelling);
    if (now - g_typed > 600) {
        g_sellMin = SellMinimum();
        HWND h[5] = {hRep, hSpeed, hJump, hCrowd, hTrip};
        for (int i = 0; i < 5; i++)
            g_times[i] = Times(h[i]);
        if (g_typed) {
            g_typed = 0;
            SaveSettings();
        }
    }  // not while a number is being typed
    in.extras.fuel = IsOn(hEndless);
    in.extras.wash = IsOn(hSoap);
    in.extras.accel = IsOn(hAccel);
    in.extras.reputation = g_times[0];
    in.extras.speed = g_times[1];
    in.extras.jump = g_times[2];
    in.extras.customers = g_times[3];
    in.transport = g_times[4];
    in.hold = IsOn(hHold);
    in.trucks = IsOn(hTrucks);
    in.safe.take = IsOn(hSafes);
    in.safe.keep = IsOn(hPicks);
    in.safe.instant = IsOn(hUnlock);
    in.safe.locked = hands;
    bool typing = GetFocus() == hSellMin;  // no sales while the limit is being typed
    in.sell.onsite = IsOn(hSellSite) && !typing;
    in.sell.online = IsOn(hSellOnline) && !typing;
    in.sell.haggling = Haggling();
    in.sell.minimum = g_sellMin;
    in.sell.locked = hands;
    in.show.on = IsOn(hShow);
    in.show.order = std::max(0, (int)SendMessageW(hShowBy, CB_GETCURSEL, 0, 0));
    in.show.color = (int)SendMessageW(hShowColor, CB_GETCURSEL, 0, 0) - 1;
    in.show.model = g_showModel;
    in.show.locked = hands;
    in.track = !g_places.empty() && IsIconic(g_wnd);
    if (!g_busy && g_plans.empty() && !g_places.empty() && now - g_queueAt > 2000)
        for (auto& x : g_waiting)
            in.waiting.push_back({x.id, !g_paused && !g_own.count(x.id) && (!x.retry || (int)(now - x.retry) >= 0)});
    in.live = !IsIconic(g_wnd) && now - g_live > 2000;
    if (g_open[6] && !IsIconic(g_wnd) && now - g_itemsAt > 3000) {
        in.items = Where();
        in.catalog = g_catalog.empty();
    }
    game::PollOut r;
    if (!RunOnMain([&] { r = game::Poll(in); }, 500) || !r.ok) {
        g_nextPoll = GetTickCount() + 5000;
        return;
    }  // main menu or loading: check less often
    SetTimer(g_wnd, TM_POLL, r.talk.open ? 80 : 300, nullptr);
    if (r.money != g_balance) {
        g_balance = r.money;
        ShowBalance();
    }
    g_deals = r.deals;
    ShowDeals();
    if (!r.sales.empty())
        Refresh(true);
    ShowSales(r);
    ShowSafes(r.safe);
    if (!r.shown.empty()) {
        Report(T(L"Moved into the showroom: {0}.", {r.shown}));
        Refresh(true);
    }
    if (in.items >= 0) {
        g_itemsAt = GetTickCount();
        if (in.items == Where()) {
            g_items = r.items;
            FillItems();
        }
        if (!r.catalog.empty()) {
            g_catalog = r.catalog;
            FillNewItems();
        }
    }
    if (r.talk.accepted)
        Report(T(L"Negotiation: {0} is accepted.", {Num(r.talk.price)}));
    if (r.fresh) {
        g_live = GetTickCount();
        LiveUpdate(r.snap);
    }
    bool sitting = !r.current.empty();
    if (sitting && r.current != g_lastId) {
        g_lastId = r.current;
        IniSet(L"LastVehicle", g_lastId);
        if (NameById(g_lastId).empty())
            Refresh(true);  // bought since the last refresh
    }
    g_sitting = sitting;
    ShowCurrent();
    if (r.odometerActive != g_odoActive) {
        g_odoActive = r.odometerActive;
        if (g_odoActive) {
            Status(T(L"Odometer: rollback without wear is active."));
            Log("odometer: wear disabled");
        }
    }
    for (auto& p : g_pending)
        if (std::find(r.onMap.begin(), r.onMap.end(), p.first) == r.onMap.end())
            p.second.seen = 0;
    for (auto& id : r.onMap) {
        Pending& p = g_pending[id];
        if (!p.seen) {
            p.seen = now | 1;
            continue;
        }
        if (now - p.seen < 10000 || hands.count(id))
            continue;  // let the game finish restoring the vehicle first
        game::Options o;
        o.wash = p.flags & 1;
        o.body = p.flags & 2;
        o.repair = p.flags & 4;
        o.plates = o.fuel = false;
        game::Result res;
        Log("after garage [%s]", game::A(id).c_str());
        if (RunOnMain([&] { res = game::Improve(id, o); }) && res.kind != game::Result::LOCKED) {
            SetPending(id, 0);
            g_result[id] = ResultText(res);
            Refresh(true);
            if (res.kind == game::Result::DONE)
                Report(T(L"Finished after leaving the garage: ") + NameById(id));
            SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
        }
        break;  // one vehicle per check; g_pending may have changed
    }
    if (!r.queue.checked)
        return;
    g_queueAt = now;
    g_frontLoaded = r.queue.loaded;
    for (auto& id : r.queue.posted)
        Unqueue(id);  // the player has posted the ad
    if (!r.queue.next.empty() && !GetCapture() && !hCell && !g_closing && IsWindowEnabled(g_wnd))
        StartQueued(r.queue.next);  // not while a list, a menu or a question is open
}

// ---------------------------------------------------------------- Activity: what the trainer is doing, what comes next
// and what it waits for
enum { ACT_NOW, ACT_NEXT, ACT_PLAN, ACT_WAITING, ACT_READY };

struct Act {
    int kind;
    std::wstring id, task, car, state;
};

static std::vector<Act> g_acts;

static std::wstring PlanId(const Job& j) {
    return L"#" + std::to_wstring(j.n);
}

static const wchar_t* NowText() {  // what the running job is doing with its vehicle
    const Job& j = g_now;
    if (g_shooting || (g_photo && (!g_repair || (g_queue.empty() && !g_photos.empty()))))
        return L"photos are being taken";
    if (j.spawn)
        return L"being created";
    if (j.sale)
        return j.mode == SALE_NEW    ? L"being put up for sale"
               : j.mode == SALE_EDIT ? L"ad is being changed"
                                     : L"being taken off sale";
    return j.zone >= 0 ? L"being teleported" : j.color >= 0 ? L"being painted" : L"being repaired";
}

static std::vector<Act> Activities() {
    std::vector<Act> r;
    const std::wstring job = g_busy ? JobName(g_now) : L"";
    if (g_busy && g_spawn)
        r.push_back({ACT_NOW, L"", job, JobCars(g_now), T(NowText())});
    else if (g_busy) {
        std::wstring now = g_sale ? g_saleId : g_shooting ? g_shot : L"";
        auto add = [&](const std::wstring& id, const wchar_t* state) {
            r.push_back({r.empty() ? ACT_NOW : ACT_NEXT, id, job, NameById(id), T(r.empty() ? NowText() : state)});
        };
        if (!now.empty())
            add(now, L"");
        for (auto& id : g_queue)
            add(id, L"comes next");
        for (auto& p : g_photos)
            add(p.first, L"photos follow");
        if (r.empty())
            r.push_back({ACT_NOW, L"", job, JobCars(g_now), T(NowText())});  // the last vehicle
    }
    for (auto& p : g_plans)
        r.push_back({ACT_PLAN, PlanId(p), JobName(p), JobCars(p), T(L"lined up")});
    std::vector<std::pair<int, const Waiting*>> queue;
    for (auto& w : g_waiting)
        if (auto p = g_places.find(w.id); p != g_places.end() && !g_job.count(w.id))
            queue.push_back({p->second, &w});
    for (auto& [n, w] : queue) {
        game::Lock lock = game::L_WAITING;
        for (auto& c : g_snap.cars)
            if (c.id == w->id)
                lock = c.lock;
        int left = w->retry ? (int)(w->retry - GetTickCount()) : 0;
        r.push_back({ACT_WAITING, w->id, T(L"Sale queue") + L" " + std::to_wstring(n), NameById(w->id),
                     g_paused                  ? T(L"paused")
                     : lock != game::L_WAITING ? T(game::W(game::LockText(lock)))
                     : left > 0 ? w->why + L" \u2013 " +
                                      T(L"next attempt in {0} min", {std::to_wstring((left + 59999) / 60000)})
                                : T(g_frontLoaded ? L"waiting for a free space"
                                                  : L"waiting until you are closer to the front parking")});
    }
    int stored = 0;
    std::wstring name;
    for (auto& c : g_snap.cars)
        if (c.garage && g_pending.count(c.id)) {
            stored++;
            name = c.name;
        }
    if (stored)
        r.push_back({ACT_READY, L"", T(L"Check the paint after the garage"),
                     stored == 1 ? name : T(L"{0} repaired vehicles", {std::to_wstring(stored)}),
                     T(L"waiting until they are driven out")});

    const struct {
        HWND h;
        const wchar_t *task, *state;
    } extras[] = {{hSellSite, L"Sell to customers on site automatically", L"waiting for customers"},
                  {hSellOnline, L"Sell to online customers automatically", L"waiting for customers"},
                  {hShow, L"Keep the showroom full", L"waiting for a free space"},
                  {hTrucks, L"Load and unload delivery trucks at once", L"waiting for a truck"},
                  {hSafes, L"Take safes from vehicles into the inventory", L"waiting for a safe"}};

    for (auto& x : extras)
        if (IsOn(x.h))
            r.push_back({ACT_READY, L"", T(x.task), L"", T(x.state)});
    if (r.empty())
        r.push_back({ACT_READY, L"", T(L"Nothing to do"), L"", L""});
    return r;
}

static std::vector<std::wstring> ChosenActs(int kind) {  // the selected vehicles of the sale queue or lined up jobs
    std::vector<std::wstring> r;
    for (int i = -1; (i = ListView_GetNextItem(hActs, i, LVNI_SELECTED)) >= 0 && i < (int)g_acts.size();)
        if (g_acts[i].kind == kind)
            r.push_back(g_acts[i].id);
    return r;
}

static void ShowActButtons() {
    auto enable = [](int id, bool on) {
        HWND h = GetDlgItem(g_content, id);
        if (!!IsWindowEnabled(h) != on)
            EnableWindow(h, on);
    };
    bool chosen = !ChosenActs(ACT_WAITING).empty() || !ChosenActs(ACT_PLAN).empty();
    enable(ID_QDROP, chosen);
    enable(ID_QFIRST, chosen);
    enable(ID_QPAUSE, !g_places.empty());
    std::wstring t = T(g_paused && !g_places.empty() ? L"Continue queue" : L"Pause queue");
    wchar_t old[64] = L"";
    HWND h = GetDlgItem(g_content, ID_QPAUSE);
    GetWindowTextW(h, old, 64);
    if (t != old) {
        SetWindowTextW(h, t.c_str());
        InvalidateRect(h, nullptr, FALSE);
    }
}

static void ShowActivity() {
    static bool inside;
    if (inside || !hActs)
        return;
    std::vector<Act> now = Activities();
    if (!std::equal(now.begin(), now.end(), g_acts.begin(), g_acts.end(), [](const Act& a, const Act& b) {
            return a.kind == b.kind && a.id == b.id && a.task == b.task && a.car == b.car && a.state == b.state;
        })) {
        inside = true;
        std::vector<std::wstring> chosen = ChosenActs(ACT_WAITING), plans = ChosenActs(ACT_PLAN);
        chosen.insert(chosen.end(), plans.begin(), plans.end());
        g_acts = now;
        int have = ListView_GetItemCount(hActs), n = (int)now.size();
        while (have > n)
            ListView_DeleteItem(hActs, --have);
        for (int i = 0; i < n; i++) {
            if (i >= have) {
                LVITEMW it{};
                it.mask = LVIF_TEXT;
                it.iItem = i;
                it.pszText = (wchar_t*)L"";
                ListView_InsertItem(hActs, &it);
            }
            SetCell(hActs, i, 0, now[i].task);
            SetCell(hActs, i, 1, now[i].car);
            SetCell(hActs, i, 2, now[i].state);
            bool on = (now[i].kind == ACT_WAITING || now[i].kind == ACT_PLAN) &&
                      std::find(chosen.begin(), chosen.end(), now[i].id) != chosen.end();
            ListView_SetItemState(hActs, i, on ? LVIS_SELECTED : 0, LVIS_SELECTED);
        }
        InvalidateRect(hActs, nullptr, FALSE);
        InvalidateRect(hSec[7], nullptr, FALSE);
        inside = false;
    }
    ShowActButtons();
}

static void DropWaiting() {
    std::vector<std::wstring> ids = ChosenActs(ACT_WAITING), plans = ChosenActs(ACT_PLAN);
    std::wstring gone;
    for (auto& id : plans)
        for (size_t i = 0; i < g_plans.size(); i++)
            if (PlanId(g_plans[i]) == id) {
                gone += (gone.empty() ? L"" : L", ") + JobName(g_plans[i]);
                g_plans.erase(g_plans.begin() + i);
                break;
            }
    if (!gone.empty())
        Status(T(L"No longer lined up: {0}.", {gone}));
    if (ids.empty())
        return;
    std::wstring name = NameById(ids[0]);
    for (auto& id : ids)
        Unqueue(id);
    Fill(Checked());
    Status(ids.size() == 1 ? T(L"{0} is no longer in the sale queue.", {name})
                           : T(L"{0} vehicles removed from the sale queue.", {std::to_wstring(ids.size())}));
}

static void FirstWaiting() {
    std::vector<std::wstring> plans = ChosenActs(ACT_PLAN);
    std::stable_partition(g_plans.begin(), g_plans.end(), [&](const Job& j) {
        return std::find(plans.begin(), plans.end(), PlanId(j)) != plans.end();
    });
    std::vector<std::wstring> ids = ChosenActs(ACT_WAITING);
    if (ids.empty())
        return;
    auto chosen = [&](const Waiting& w) { return std::find(ids.begin(), ids.end(), w.id) != ids.end(); };
    for (auto& w : g_waiting)
        if (chosen(w))
            w.retry = 0;
    std::stable_partition(g_waiting.begin(), g_waiting.end(), chosen);
    QueueChanged();
    Fill(Checked());
}

static void RunDiagnostics() {
    std::wstring p = std::wstring(g_api->dir) + L"CDSTrainer-Diagnostics.txt";
    FILE* f = _wfopen(p.c_str(), L"w");
    if (!f) {
        Status(T(L"The diagnostics file cannot be written."));
        return;
    }
    fprintf(f, "Car Dealer Simulator Trainer %ls\n", VERSION);
    bool ok = RunOnMain([&] { game::Diagnose(f); }, 30000);
    fclose(f);
    Status(T(ok ? L"Diagnostics saved: CDSTrainer-Diagnostics.txt (in the trainer folder)"
                : L"The game is not responding right now (loading?). Try again in a moment."));
}

static void SaveSettings() {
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

// ---------------------------------------------------------------- Layout and look
// The window has two panels: the content, which scrolls if the window is too small, and the status bar at the bottom.
// Controls get their places in Arrange(); nothing is placed in CreateControls().
static HDWP g_dwp;

static void Put(HWND h, int x, int y, int w, int ht) {
    if (g_dwp)
        g_dwp = DeferWindowPos(g_dwp, h, nullptr, x, y, w, ht, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void Hide(HWND h) {
    if (g_dwp)
        g_dwp = DeferWindowPos(g_dwp, h, nullptr, 0, 0, 0, 0,
                               SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW);
}

// The colors of the table and how to lock a vehicle, below the table. Items that do not fit go to the next line.
static HWND hLegend;

static int Legend(HDC dc, int w, bool draw) {  // returns the height

    static const struct {
        COLORREF color;
        const wchar_t* text;
    } items[] = {{C_TEXT, L"editable"},
                 {C_NEW, L"new vehicle"},
                 {C_SALE, L"for sale"},
                 {C_WAIT, L"waiting for a sales space"},
                 {C_OWN, L"locked by you"},
                 {C_LOCKED, L"not editable right now"},
                 {C_MUTED, L"Right-click a vehicle to lock or unlock it"},
                 {C_MUTED, L"Shift+click a title to sort by several columns"}};

    int x = 0, y = 0;
    HGDIOBJ of = SelectObject(dc, g_font);
    SetBkMode(dc, TRANSPARENT);
    for (auto& i : items) {
        std::wstring t = T(i.text);
        SIZE z{};
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &z);
        int box = i.color == C_MUTED ? 0 : S(16);
        if (x && x + box + z.cx > w) {
            x = 0;
            y += S(20);
        }
        if (draw) {
            if (box) {
                RECT q{x, y + S(5), x + S(10), y + S(15)};
                HBRUSH b = CreateSolidBrush(i.color);
                FillRect(dc, &q, b);
                DeleteObject(b);
            }
            SetTextColor(dc, i.color);
            TextOutW(dc, x + box, y + (S(20) - z.cy) / 2, t.c_str(), (int)t.size());
        }
        x += box + z.cx + S(20);
    }
    SelectObject(dc, of);
    return y + S(20);
}

// Free spaces of every parking area, above the table. An area that is not loaded keeps its last known numbers in gray.
static HWND hSpaces;

struct Space {
    game::Area area;
    bool known;
};

static std::vector<Space> g_spaces;
static int g_spacesH;

static int Spaces(HDC dc, int w, bool draw) {  // returns the height
    int x = 0, y = 0;
    HGDIOBJ of = SelectObject(dc, g_font);
    SetBkMode(dc, TRANSPARENT);
    auto width = [&](const std::wstring& t) {
        SIZE z{};
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &z);
        return (int)z.cx;
    };
    auto text = [&](int at, const std::wstring& t, COLORREF c) {
        if (draw) {
            RECT r{at, y, w, y + S(20)};
            SetTextColor(dc, c);
            DrawTextW(dc, t.c_str(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    };
    std::wstring head = T(L"Free spaces:");
    text(0, head, C_MUTED);
    x = width(head) + S(16);
    for (auto& s : g_spaces) {
        const game::Area& a = s.area;
        std::wstring all = std::to_wstring(a.total), free = std::to_wstring(a.free);
        std::wstring name = a.type == game::PLACE_GARAGE     ? T(L"underground garage")
                            : a.type == game::PLACE_SHOWROOM ? T(L"showroom")
                                                             : ZoneName(a.type);
        if (!name.empty())
            name[0] = (wchar_t)towupper(name[0]);
        std::wstring rest =
            a.total ? L" / " + all : T(a.type == game::PLACE_TRANSPORTER ? L"without trailer" : L"too far away");
        SelectObject(dc, g_fontBold);
        int fw = a.total ? width(free) : 0,
            most = a.total ? width(all) : 0;  // room for the highest number, so that the line does not jump
        SelectObject(dc, g_font);
        int nw = width(name) + S(6), rw = width(rest);
        if (x && x + nw + most + rw > w) {
            x = 0;
            y += S(20);
        }
        text(x, name, s.known ? C_TEXT : C_LOCKED);
        if (a.total) {
            SelectObject(dc, g_fontBold);
            text(x + nw, free, !s.known ? C_LOCKED : a.free ? C_NEW : C_FULL);
            SelectObject(dc, g_font);
        }
        text(x + nw + fw, rest, s.known ? C_MUTED : C_LOCKED);
        x += nw + most + rw + S(24);
    }
    SelectObject(dc, of);
    return y + S(20);
}

static void ShowSpaces() {
    std::vector<Space> now;
    if (g_snap.err.empty())
        for (auto& a : g_snap.areas) {
            if (a.type == game::PLACE_OFFICE || a.type == game::PLACE_WHOLESALER)
                continue;
            Space s{a, a.total > 0 || a.type == game::PLACE_TRANSPORTER};
            if (!s.known)
                for (auto& o : g_spaces)
                    if (o.area.type == a.type)
                        s.area = o.area;
            now.push_back(s);
        }
    bool same =
        std::equal(now.begin(), now.end(), g_spaces.begin(), g_spaces.end(), [](const Space& a, const Space& b) {
            return a.known == b.known && a.area.type == b.area.type && a.area.total == b.area.total &&
                   a.area.free == b.area.free;
        });
    if (same)
        return;
    g_spaces = now;
    RECT r;
    GetClientRect(hSpaces, &r);
    HDC dc = GetDC(hSpaces);
    int h = Spaces(dc, r.right, false);
    ReleaseDC(hSpaces, dc);
    if (h != g_spacesH)
        Layout();
    else
        InvalidateRect(hSpaces, nullptr, FALSE);
}

// Returns the height of everything for this width; places the controls only if apply is set.
static int Arrange(int cw, int tableH, bool apply) {
    HDWP keep = g_dwp;
    if (!apply)
        g_dwp = nullptr;
    std::vector<Card> cards;
    const int M = S(16), P = S(20), x0 = M + P, iw = std::max(cw - 2 * x0, S(600)), top = apply ? -g_scroll : 0;
    int y = top;
    // Title bar
    Put(hTitle, M + S(2), y + S(12), S(340), S(32));
    Put(hSub, M + S(3), y + S(44), S(240), S(18));
    int bx = cw - M;
    bx -= S(116);
    Put(GetDlgItem(g_content, ID_RELOAD), bx, y + S(20), S(116), S(34));
    bx -= S(124);
    Put(GetDlgItem(g_content, ID_DIAG), bx, y + S(20), S(116), S(34));
    bx -= S(154);
    Put(GetDlgItem(g_content, ID_RESET), bx, y + S(20), S(146), S(34));
    bx -= S(180);
    Put(hLang, bx, y + S(24), S(172), S(300));
    {
        int lw = cw < S(1010) ? 0 : S(90);
        bx -= lw + S(6);
        Put(hLangLabel, bx, y + S(28), lw, S(20));
    }  // no room for the label in a narrow window
    y += S(74);
    // Vehicle table
    {
        bool wide = iw >= S(1180);
        int th = wide ? S(50) : S(88);
        HDC dc = GetDC(g_content);
        int lh = Legend(dc, iw, false), sh = Spaces(dc, iw, false);
        ReleaseDC(g_content, dc);
        const int head = th, spaces = sh + S(18);
        th += spaces;
        Card c{{M, y, cw - M, y + th + tableH}, head, {}};
        Put(hListTitle, x0, y + S(14), S(130), S(24));
        {
            int sw = std::min(S(260), iw / 3);
            Put(hCount, x0 + S(134), y + S(17), iw - S(134) - sw - S(60) - (wide ? S(326) + S(208) : 0), S(20));
            int lx = wide ? cw - x0 - sw - S(38) - S(518) : x0, ly = wide ? y : y + S(38);
            Put(GetDlgItem(g_content, ID_WORN), lx, ly + S(10), S(176), S(30));
            Put(hLimitLabel, lx + S(184), ly + S(17), S(42), S(20));
            Put(hLimit, lx + S(228), ly + S(13), S(40), S(24));
            Put(hLimitUnit, lx + S(272), ly + S(17), S(16), S(20));
            Put(hFilter, wide ? cw - x0 - sw - S(38) - S(208) : cw - x0 - S(200), ly + S(13), S(200), S(300));
            Put(hSearch, cw - x0 - sw - S(38), y + S(13), sw, S(24));
            Put(GetDlgItem(g_content, ID_CLEAR), cw - x0 - S(32), y + S(10), S(32), S(30));
        }
        Put(hSpaces, x0, y + head + S(9), iw, sh);
        if (apply)
            g_spacesH = sh;
        Put(hList, M + 1, y + th, cw - 2 * M - 2, std::max(tableH - lh - S(18), S(40)));
        Put(hLegend, x0, y + th + tableH - lh - S(8), iw, lh);
        cards.push_back(c);
        y += th + tableH + S(14);
    }
    // Sections
    auto section = [&](int k, auto&& body) {
        const int head = S(48);
        Card c{{M, y, cw - M, y + head}, head, {}};
        Put(hSec[k], M + 1, y + 1, cw - 2 * M - 2, head - 2);
        if (g_open[k]) {
            int h = body(y + head, c);
            c.r.bottom += h;
        } else
            for (HWND h : g_secCtl[k])
                Hide(h);
        cards.push_back(c);
        y = c.r.bottom + S(12);
    };
    section(7, [&](int b, Card&) {
        bool wide = iw >= S(1180);
        int ry = b + S(14), w = wide ? iw * 62 / 100 : iw, h = S(190), log = wide ? iw - w - S(16) : iw;
        Put(hActs, x0, ry, w, h);
        int by = ry + h + S(12), x = x0;
        for (int k : {(int)ID_QDROP, (int)ID_QFIRST, (int)ID_QPAUSE}) {
            int bw = S(k == ID_QDROP ? 220 : 160);
            Put(GetDlgItem(g_content, k), x, by, bw, S(34));
            x += bw + S(8);
        }
        if (wide)
            Put(hLog, x0 + w + S(16), ry, log, h);
        else {
            Put(hLog, x0, by + S(46), iw, S(130));
            by += S(142);
        }
        if (apply)
            ActWidths(w, log);
        return by + S(34) + S(18) - b;
    });
    section(0, [&](int b, Card& c) {
        int ry = b + S(16);
        Put(hScopeLabel, x0, ry + S(8), S(120), S(20));
        int w0 = S(170), w1 = S(150), w2 = std::max(S(230), std::min(S(400), iw - S(124) - w0 - w1 - S(16))),
            sx = x0 + S(124);
        Put(hScope[0], sx, ry, w0, S(36));
        Put(hScope[1], sx + w0 + S(8), ry, w1, S(36));
        Put(hScope[2], sx + w0 + w1 + S(16), ry, w2, S(36));
        int t = ry + S(58), gap = S(32), A = std::max(S(410), iw * 46 / 100), B = (iw - A - 2 * gap) / 2;
        int xa = x0, xb = x0 + A + gap, xc = xb + B + gap, half = A / 2;
        c.lines = {xb - gap / 2, xc - gap / 2};
        Put(hHeadRepair, xa, t, A, S(22));
        Put(hHeadTele, xb, t, B, S(22));
        Put(hHeadPaint, xc, t, B, S(22));
        int cy = t + S(32);
        HWND boxes[6] = {hWash, hRepair, hBody, hFuel, hPlates, hKm};
        for (int i = 0; i < 6; i++)
            Put(boxes[i], xa + (i % 2) * half, cy + (i / 2) * S(28), half - S(8), S(24));
        int py = cy + 3 * S(28) + S(8);
        Put(hPartsLabel, xa, py + S(5), S(56), S(20));
        Put(hParts, xa + S(58), py, half - S(70), S(300));
        Put(hPhoto, xa + half, py + S(2), half - S(8), S(24));
        int by = py + S(46);
        Put(GetDlgItem(g_content, ID_SEL), xa, by, std::min(S(210), A), S(38));
        Put(hZoneLabel, xb, cy, B, S(20));
        Put(hZone, xb, cy + S(24), B, S(420));
        Put(GetDlgItem(g_content, ID_TELEPORT), xb, by, std::min(S(210), B), S(38));
        Put(hColorLabel, xc, cy, B, S(20));
        Put(hColor, xc, cy + S(24), B, S(560));
        Put(hColorNote, xc, cy + S(62), B, S(52));
        Put(GetDlgItem(g_content, ID_PAINT), xc, by, std::min(S(210), B), S(38));
        return by + S(38) + S(22) - b;
    });
    section(4, [&](int b, Card&) {
        int ry = b + S(14);
        Put(hSaleHint, x0, ry, iw, S(20));
        ry += S(32);
        Put(hRangeLabel, x0, ry + S(8), S(76), S(20));
        Put(hRange, x0 + S(80), ry + S(4), S(300), S(300));
        if (SendMessageW(hRange, CB_GETCURSEL, 0, 0) == game::PRICE_OWN)
            Put(hPrice, x0 + S(388), ry + S(4), S(110), S(24));
        else
            Hide(hPrice);
        int bw = S(182), sx = x0 + S(514);
        if (sx + 4 * (bw + S(8)) > x0 + iw + S(8)) {
            ry += S(42);
            sx = x0;
            bw = std::min(bw, (iw - S(24)) / 4);
        }
        for (int k : {(int)ID_SALE, (int)ID_EDITAD, (int)ID_OFFSALE, (int)ID_LOADAD}) {
            Put(GetDlgItem(g_content, k), sx, ry - S(2), bw, S(36));
            sx += bw + S(8);
        }
        ry += S(46);
        HWND opt[6] = {hFixed, hLeasing, hOnline, hWarranty, hSalePark, hSalePhotos};
        int n = std::max(1, std::min(4, iw / S(330))), colW = iw / n;
        for (int i = 0; i < 6; i++)
            Put(opt[i], x0 + (i % n) * colW, ry + (i / n) * S(28), colW - S(12), S(24));
        ry += (6 + n - 1) / n * S(28) + S(14);
        Put(hShow, x0, ry + S(2), S(300), S(24));
        int x = x0 + S(312);
        if (iw < S(1240)) {
            ry += S(34);
            x = x0;
        }
        const int label[3] = {S(82), S(60), S(50)}, box[3] = {S(200), S(210), S(150)};
        HWND b3[3] = {hShowBy, hShowModel, hShowColor};
        for (int i = 0; i < 3; i++) {
            if (x + label[i] + box[i] > x0 + iw) {
                ry += S(34);
                x = x0;
            }
            Put(hShowLabel[i], x, ry + S(4), label[i], S(20));
            Put(b3[i], x + label[i], ry, box[i], S(420));
            x += label[i] + box[i] + S(16);
        }
        return ry + S(30) + S(14) - b;
    });
    section(5, [&](int b, Card&) {
        int ry = b + S(14), gap = S(16), n = iw >= S(1000) ? 4 : 2, w = (iw - (n - 1) * gap) / n;
        Put(hSpawnHint, x0, ry, iw, S(20));
        ry += S(30);
        HWND label[4] = {hBrandLabel, hModelLabel, hNewColorLabel, hNewZoneLabel},
             box[4] = {hBrand, hModel, hNewColor, hNewZone};
        for (int i = 0; i < 4; i++) {
            int x = x0 + (i % n) * (w + gap), yy = ry + (i / n) * S(60);
            Put(label[i], x, yy, w, S(20));
            Put(box[i], x, yy + S(22), w, S(i == 2 ? 560 : 420));
        }
        ry += 4 / n * S(60) + S(6);
        Put(GetDlgItem(g_content, ID_SPAWN), x0, ry, S(210), S(38));
        return ry + S(38) + S(18) - b;
    });
    section(1, [&](int b, Card&) {
        int ry = b + S(18);
        Put(hTalkLabel, x0, ry + S(5), S(130), S(20));
        Put(hTalk, x0 + S(134), ry, S(280), S(300));
        Put(hBuying, x0 + S(434), ry + S(2), S(110), S(24));
        Put(hSelling, x0 + S(548), ry + S(2), S(120), S(24));
        if (iw > S(960))
            Put(hTalkHint, x0 + S(684), ry + S(5), iw - S(684), S(20));
        else
            Hide(hTalkHint);
        ry += S(46);
        int n = iw >= S(1180) ? 4 : 2, colW = n == 4 ? S(290) : iw / 2;
        HWND au[2] = {hSellSite, hSellOnline};
        for (int i = 0; i < 4; i++) {
            int x = x0 + (i % n) * colW, yy = ry + (i / n) * S(32);
            if (i < 2) {
                Put(au[i], x, yy, colW - S(10), S(24));
                continue;
            }
            if (i == 2) {
                Put(hHaggleLabel, x, yy + S(3), S(80), S(20));
                Put(hHaggle, x + S(82), yy, S(190), S(200));
                continue;
            }
            Put(hSellMinLabel, x, yy + S(3), S(76), S(20));
            Put(hSellMin, x + S(80), yy, S(44), S(24));
            Put(hSellMinUnit, x + S(130), yy + S(3), colW - S(140), S(20));
        }
        ry += (n == 4 ? 1 : 2) * S(32);
        Put(hSellHint, x0, ry, iw, S(20));
        ry += S(36);
        Put(hBalance, x0, ry + S(7), S(250), S(20));
        Put(hMoney, x0 + S(254), ry + S(2), S(160), S(28));
        Put(GetDlgItem(g_content, ID_SETMONEY), x0 + S(426), ry, S(190), S(34));
        return ry + S(34) + S(20) - b;
    });
    section(2, [&](int b, Card&) {
        int n = std::max(1, std::min(3, iw / S(490))), colW = iw / n, ry = b + S(16);
        for (int k = 0; k <= game::DEALS; k++) {
            int x = x0 + (k % n) * colW, yy = ry + (k / n) * S(42);
            if (k == game::DEALS) {
                Put(hHold, x, yy + S(6), colW - S(10), S(24));
                break;
            }
            Put(hDealName[k], x, yy + S(8), S(150), S(20));
            Put(hDeal[k], x + S(152), yy + S(8), S(124), S(20));
            for (int j = 0; j < 3; j++)
                Put(GetDlgItem(g_content, ID_DEAL + 3 * k + j), x + S(280) + j * S(70), yy, S(64), S(34));
        }
        return S(16) + (game::DEALS + n) / n * S(42) + S(10);
    });
    section(3, [&](int b, Card&) {
        int ry = b + S(14);
        Put(hExtraHint, x0, ry, iw, S(20));
        ry += S(30);
        HWND ex[9] = {hTablet, hTrucks, hEndless, hSoap, hAccel, hOdo, hSafes, hPicks, hUnlock};
        int n = std::max(1, std::min(4, iw / S(360))), colW = iw / n;
        for (int i = 0; i < 9; i++)
            Put(ex[i], x0 + (i % n) * colW, ry + (i / n) * S(30), colW - S(12), S(24));
        ry += (9 + n - 1) / n * S(30) + S(10);
        int m = std::max(1, iw >= S(1550) ? 5 : std::min(3, iw / S(310))), w3 = iw / m;
        for (int i = 0; i < 5; i++) {
            int x = x0 + (i % m) * w3, yy = ry + (i / m) * S(42);
            Put(hTimesLabel[i], x, yy + S(8), S(124), S(20));
            Put(hTimesX[i], x + S(126), yy + S(8), S(14), S(20));
            Put(GetDlgItem(g_content, ID_STEP + 2 * i), x + S(144), yy + S(1), S(34), S(32));
            Put(GetDlgItem(g_content, ID_TIMES + i), x + S(182), yy + S(3), S(50), S(28));
            Put(GetDlgItem(g_content, ID_STEP + 2 * i + 1), x + S(236), yy + S(1), S(34), S(32));
        }
        return ry + (5 + m - 1) / m * S(42) + S(8) - b;
    });
    section(6, [&](int b, Card&) {
        int ry = b + S(14);
        for (int k = 0; k < 2; k++)
            Put(GetDlgItem(g_content, ID_WHERE + k), x0 + k * S(138), ry, S(130), S(34));
        Put(hItemSearch, x0 + S(292), ry + S(5), S(240), S(24));
        Put(hItemCount, x0 + S(548), ry + S(8), iw - S(548), S(20));
        ry += S(42);
        Put(hItemHint, x0, ry, iw, S(20));
        ry += S(26);
        Put(hItems, x0, ry, iw, S(360));
        ItemWidths(iw);
        ry += S(374);
        Put(hItemText[0], x0, ry + S(8), S(120), S(20));
        Put(hNewKind, x0 + S(124), ry + S(5), S(150), S(300));
        Put(hNewItem, x0 + S(282), ry + S(5), S(300), S(420));
        int x = x0 + S(598);
        if (iw < S(1050)) {
            ry += S(42);
            x = x0 + S(124);
        }
        Put(hItemText[1], x, ry + S(8), S(56), S(20));
        Put(hNewNum, x + S(58), ry + S(4), S(56), S(26));
        x += S(130);
        Put(hItemText[2], x, ry + S(8), S(66), S(20));
        Put(hNewCond, x + S(68), ry + S(4), S(44), S(26));
        Put(hItemText[3], x + S(116), ry + S(8), S(16), S(20));
        x += S(144);
        Put(GetDlgItem(g_content, ID_ITEMADD), x, ry, S(150), S(34));
        return ry + S(34) + S(18) - b;
    });
    int total = y + S(4) - top;
    if (apply)
        g_cards = cards;
    else
        g_dwp = keep;
    return total;
}

static void BarLayout() {  // the status shares its line with the progress of a job
    RECT rc;
    GetClientRect(g_wnd, &rc);
    int w = rc.right;
    MoveWindow(hStatus, S(18), S(14), std::max(S(100), w - S(36) - (g_busy ? S(350) : 0)), S(20), TRUE);
    MoveWindow(hBar, w - S(350), S(17), S(220), S(12), TRUE);
    MoveWindow(hCancel, w - S(120), S(7), S(104), S(32), TRUE);
}

static void Layout() {
    static bool inside;
    if (!g_content || inside)
        return;
    inside = true;
    RECT rc;
    GetClientRect(g_wnd, &rc);
    int barH = S(46);
    MoveWindow(g_bar, 0, rc.bottom - barH, rc.right, barH, TRUE);
    MoveWindow(g_content, 0, 0, rc.right, std::max(0, (int)rc.bottom - barH), TRUE);
    BarLayout();
    int tableH = 0, total = 0;
    for (int pass = 0; pass < 2; pass++) {  // the scroll bar takes width, so measure again once it shows
        RECT cr;
        GetClientRect(g_content, &cr);
        int fixed = Arrange(cr.right, 0, false);
        tableH = std::max(S(260), (int)cr.bottom - fixed);
        total = fixed + tableH;
        g_contentH = total;
        g_scroll = std::max(0, std::min(g_scroll, total - (int)cr.bottom));
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
        si.nMax = total - 1;
        si.nPage = (UINT)std::max(1L, cr.bottom);
        si.nPos = g_scroll;
        if (total <= cr.bottom)
            si.fMask &= ~SIF_DISABLENOSCROLL;
        SetScrollInfo(g_content, SB_VERT, &si, TRUE);
    }
    RECT cr;
    GetClientRect(g_content, &cr);
    g_dwp = BeginDeferWindowPos(150);
    Arrange(cr.right, tableH, true);
    if (g_dwp)
        EndDeferWindowPos(g_dwp);
    g_dwp = nullptr;
    RedrawWindow(g_content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    inside = false;
}

static void PaintPanel(HWND h, HDC dc) {
    RECT r;
    GetClientRect(h, &r);
    FillRect(dc, &r, h == g_bar ? g_cardBrush : g_bgBrush);
    HPEN line = CreatePen(PS_SOLID, 1, C_LINE);
    HGDIOBJ op = SelectObject(dc, line);
    if (h == g_bar) {
        MoveToEx(dc, 0, 0, nullptr);
        LineTo(dc, r.right, 0);
    } else {
        HGDIOBJ ob = SelectObject(dc, g_cardBrush);
        for (auto& c : g_cards) {
            RoundRect(dc, c.r.left, c.r.top, c.r.right, c.r.bottom, S(14), S(14));
            if (c.r.bottom - c.r.top > c.head + 2) {
                MoveToEx(dc, c.r.left + 1, c.r.top + c.head, nullptr);
                LineTo(dc, c.r.right - 1, c.r.top + c.head);
                for (int x : c.lines) {
                    MoveToEx(dc, x, c.r.top + c.head + S(70), nullptr);
                    LineTo(dc, x, c.r.bottom - S(18));
                }
            }
        }
        SelectObject(dc, ob);
    }
    SelectObject(dc, op);
    DeleteObject(line);
}

static void Scroll(int to) {
    RECT cr;
    GetClientRect(g_content, &cr);
    int old = g_scroll;
    g_scroll = std::max(0, std::min(to, g_contentH - (int)cr.bottom));
    if (g_scroll != old)
        Layout();
}

static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
    case WM_NOTIFY:
    case WM_DRAWITEM:
        return SendMessageW(g_wnd, m, wp, lp);
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HWND c = (HWND)lp;
        bool bg = g_onBg.count(c) > 0;
        SetBkColor((HDC)wp, bg ? C_BG : C_CARD);
        SetTextColor((HDC)wp, g_muted.count(c) ? C_MUTED : C_TEXT);
        return (LRESULT)(bg ? g_bgBrush : g_cardBrush);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PRINTCLIENT:
        PaintPanel(h, (HDC)wp);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom));
        HGDIOBJ ob = SelectObject(mem, bmp);
        PaintPanel(h, mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);
        int p = g_scroll;
        switch (LOWORD(wp)) {
        case SB_LINEUP:
            p -= S(40);
            break;
        case SB_LINEDOWN:
            p += S(40);
            break;
        case SB_PAGEUP:
            p -= (int)si.nPage;
            break;
        case SB_PAGEDOWN:
            p += (int)si.nPage;
            break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
            p = si.nTrackPos;
            break;
        case SB_TOP:
            p = 0;
            break;
        case SB_BOTTOM:
            p = si.nMax;
            break;
        }
        Scroll(p);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (h == g_content) {
            Scroll(g_scroll - GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA);
            return 0;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static std::wstring ScopeText(int i);
static const wchar_t* const SECTIONS[8] = {L"Edit vehicles",         L"Trading and balance",    L"Contracts and offers",
                                           L"Player and extras",     L"Put up for sale",        L"Spawn a vehicle",
                                           L"Inventory and storage", L"Activity and sale queue"};

static std::wstring SectionSummary(int k) {
    if (k == 7) {
        std::wstring r;
        if (!g_acts.empty() && g_acts[0].kind == ACT_NOW)
            r = g_acts[0].task + L": " + g_acts[0].car;
        if (!g_places.empty())
            r += (r.empty() ? L"" : L" \u00B7 ") + T(L"{0} in the sale queue", {std::to_wstring(g_places.size())}) +
                 (g_paused ? L" (" + T(L"paused") + L")" : L"");
        return r;
    }
    if (k == 0) {
        size_t n = Chosen().size();
        return n ? T(L"{0} ticked", {std::to_wstring(n)}) : L"";
    }
    if (k == 1) {
        std::wstring r;
        int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0);
        if (f > 0 && (IsOn(hBuying) || IsOn(hSelling))) {
            wchar_t t[128] = L"";
            SendMessageW(hTalk, CB_GETLBTEXT, f, (LPARAM)t);
            r = T(L"Negotiations:") + L" " + t +
                (IsOn(hBuying) && IsOn(hSelling) ? L"" : L" (" + T(IsOn(hBuying) ? L"Buying" : L"Selling") + L")");
        }
        if (IsOn(hSellSite) || IsOn(hSellOnline))
            r += (r.empty() ? L"" : L" \u00B7 ") + T(L"automatic sale");
        return r;
    }
    if (k == 4)
        return ScopeText(g_scope) + (IsOn(hShow) ? L" \u00B7 " + T(L"showroom") : L"");
    if (k == 5) {
        int m = SpawnModel();
        return m < 0 ? L"" : std::wstring(game::MODELS[m].brand) + L" " + game::MODELS[m].name;
    }
    if (k == 6)
        return L"";
    if (k == 2)
        return IsOn(hHold) ? T(L"time is held") : L"";
    int n = IsOn(hTablet) + IsOn(hTrucks) + IsOn(hEndless) + IsOn(hSoap) + IsOn(hAccel) + IsOn(hOdo) + IsOn(hSafes) +
            IsOn(hPicks) + IsOn(hUnlock) + (g_times[0] > 1) + (g_times[1] > 1) + (g_times[2] > 1) + (g_times[3] > 1) +
            (g_times[4] > 1);
    return n ? T(L"{0} active", {std::to_wstring(n)}) : L"";
}

static std::wstring ScopeText(int i) {
    if (i == 0)
        return T(L"Ticked ({0})", {std::to_wstring(Chosen().size())});
    if (i == 1) {
        int n = 0;
        for (auto& c : g_snap.cars)
            n += c.lock == game::L_FREE && !c.service;
        return T(L"All ({0})", {std::to_wstring(n)});
    }
    std::wstring n = g_lastId.empty() ? L"" : NameById(g_lastId);
    return n.empty() ? T(L"Current/last vehicle: unknown") : T(g_sitting ? L"Current: {0}" : L"Last: {0}", {n});
}

static void DrawButton(DRAWITEMSTRUCT* d) {
    int id = (int)d->CtlID;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    bool down = d->itemState & ODS_SELECTED, off = d->itemState & ODS_DISABLED, hot = !off && g_hot == d->hwndItem;
    FillRect(dc, &r, g_onBg.count(d->hwndItem) ? g_bgBrush : g_cardBrush);
    SetBkMode(dc, TRANSPARENT);
    if (id >= ID_SECTION && id < ID_SECTION + 8) {
        int k = id - ID_SECTION;
        RECT a = r;
        if (hot || down) {
            HBRUSH b = CreateSolidBrush(down ? C_DOWN : C_HOT);
            HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, r.left + S(4), r.top + S(4), r.right - S(4) + 1, r.bottom - S(4) + 1, S(10), S(10));
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
        }
        {  // arrow: down when open, right when folded
            int cx = r.left + S(26), cy = (r.top + r.bottom) / 2, d = S(5);
            POINT q[3];
            if (g_open[k]) {
                q[0] = {cx - d, cy - d / 2};
                q[1] = {cx + d, cy - d / 2};
                q[2] = {cx, cy + d / 2 + 1};
            } else {
                q[0] = {cx - d / 2, cy - d};
                q[1] = {cx - d / 2, cy + d};
                q[2] = {cx + d / 2 + 1, cy};
            }
            HBRUSH b = CreateSolidBrush(C_MUTED);
            HPEN n = CreatePen(PS_SOLID, 1, C_MUTED);
            HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, n);
            Polygon(dc, q, 3);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
            DeleteObject(n);
        }
        SelectObject(dc, g_fontSec);
        SetTextColor(dc, C_TEXT);
        a.left = r.left + S(44);
        std::wstring t = T(SECTIONS[k]);
        DrawTextW(dc, t.c_str(), -1, &a, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SIZE sz;
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
        SelectObject(dc, g_font);
        SetTextColor(dc, C_MUTED);
        a.left += sz.cx + S(24);
        a.right -= S(20);
        std::wstring s = SectionSummary(k);
        DrawTextW(dc, s.c_str(), -1, &a, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    } else {  // rounded buttons: blue for the main actions and the chosen vehicles, white for the rest
        bool scope = id >= ID_SCOPE && id < ID_SCOPE + 3,
             on = scope ? g_scope == id - ID_SCOPE
                        : id == ID_WHERE + g_where || id == ID_SEL || id == ID_TELEPORT || id == ID_PAINT ||
                              id == ID_SALE || id == ID_SPAWN || id == ID_ITEMADD;
        COLORREF fill = off  ? (on ? RGB(214, 218, 223) : C_BG)
                        : on ? (down  ? C_ACCENT_DOWN
                                : hot ? C_ACCENT_HOT
                                      : C_ACCENT)
                             : (down  ? C_DOWN
                                : hot ? C_HOT
                                      : C_CARD);
        HPEN pen = CreatePen(PS_SOLID, 1, on ? fill : off ? C_LINE : hot ? RGB(140, 170, 205) : RGB(200, 205, 212));
        HBRUSH br = CreateSolidBrush(fill);
        HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
        RoundRect(dc, r.left, r.top, r.right, r.bottom, S(12), S(12));
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(pen);
        DeleteObject(br);
        SelectObject(dc, on ? g_fontBold : g_font);
        SetTextColor(dc, on ? RGB(255, 255, 255) : off ? RGB(160, 165, 172) : C_TEXT);
        std::wstring t;
        if (scope)
            t = ScopeText(id - ID_SCOPE);
        else {
            wchar_t b[128] = L"";
            GetWindowTextW(d->hwndItem, b, 128);
            t = b;
        }
        RECT a = r;
        InflateRect(&a, -S(r.right - r.left < S(60) ? 2 : 10), 0);
        DrawTextW(dc, t.c_str(), -1, &a, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
        RECT f = r;
        InflateRect(&f, -S(4), -S(4));
        DrawFocusRect(dc, &f);
    }
}

static void Redraw(HWND h) {
    if (h)
        InvalidateRect(h, nullptr, FALSE);
}

static void RedrawHeads() {
    for (HWND h : hSec)
        Redraw(h);
    for (HWND h : hScope)
        Redraw(h);
}

// The check box is a child of the header, so it scrolls along with the table.
static LRESULT CALLBACK HeaderProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_COMMAND && (HWND)lp == hTick) {
        if (HIWORD(wp) == BN_CLICKED)
            SendMessageW(g_wnd, WM_COMMAND, wp, lp);
        return 0;
    }
    if (m == WM_SIZE)
        SetWindowPos(hTick, nullptr, S(6), std::max(0, (HIWORD(lp) - S(13)) / 2), S(13), S(13),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    if (m == WM_NCDESTROY)
        pRemoveWindowSubclass(h, HeaderProc, id);
    return pDefSubclassProc(h, m, wp, lp);
}

static HWND Head(const wchar_t* text, int sec) {
    HWND h = TCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, sec);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_fontBold, TRUE);
    return h;
}

static HWND Muted(const wchar_t* text, int sec, DWORD st = SS_LEFT) {
    HWND h = TCtl(L"STATIC", text, st | SS_NOPREFIX, 0, sec);
    g_muted.insert(h);
    return h;
}

static HWND Pill(const wchar_t* text, int id, int sec) {
    return TCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id, sec);
}

static void CreateControls() {
    // Title bar
    hTitle = Ctl(L"STATIC", L"Car Dealer Simulator Trainer", SS_LEFT | SS_NOPREFIX, 0);
    SendMessageW(hTitle, WM_SETFONT, (WPARAM)g_fontTitle, TRUE);
    g_onBg.insert(hTitle);
    hSub = Ctl(L"STATIC", VERSION, SS_LEFT | SS_NOPREFIX, 0);
    g_onBg.insert(hSub);
    g_muted.insert(hSub);
    hLangLabel = TCtl(L"STATIC", L"Language:", SS_RIGHT, 0);
    g_onBg.insert(hLangLabel);
    hLang = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_LANG);
    g_onBg.insert(TCtl(L"BUTTON", L"Reset all", BS_OWNERDRAW | WS_TABSTOP, ID_RESET));
    g_onBg.insert(TCtl(L"BUTTON", L"Diagnostics", BS_OWNERDRAW | WS_TABSTOP, ID_DIAG));
    g_onBg.insert(TCtl(L"BUTTON", L"Reload", BS_OWNERDRAW | WS_TABSTOP, ID_RELOAD));

    // Vehicle table
    hListTitle = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0);
    g_texts.push_back({hListTitle, L"Vehicles"});
    SendMessageW(hListTitle, WM_SETFONT, (WPARAM)g_fontSec, TRUE);
    hCount = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0);
    g_muted.insert(hCount);
    hSearch = Ctl(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, ID_SEARCH, -1, WS_EX_CLIENTEDGE);
    SendMessageW(hSearch, EM_SETLIMITTEXT, 60, 0);
    Ctl(L"BUTTON", L"\u00D7", BS_OWNERDRAW | WS_TABSTOP, ID_CLEAR);
    hFilter = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_FILTER);
    TCtl(L"BUTTON", L"Tick unrepaired", BS_OWNERDRAW | WS_TABSTOP, ID_WORN);
    hLimitLabel = TCtl(L"STATIC", L"below", SS_RIGHT, 0);
    hLimitUnit = Ctl(L"STATIC", L"%", SS_LEFT, 0);
    hLimit = Ctl(L"EDIT", std::to_wstring(std::min(std::max(IniInt(L"ConditionLimit", 100), 1), 100)).c_str(),
                 ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_LIMIT, -1, WS_EX_CLIENTEDGE);
    SendMessageW(hLimit, EM_SETLIMITTEXT, 3, 0);
    hList = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP, ID_LIST);
    pSetWindowSubclass(hList, ListProc, 3, 0);
    hLegend = Ctl(L"STATIC", L"", SS_OWNERDRAW, 0);
    hSpaces = Ctl(L"STATIC", L"", SS_OWNERDRAW, 0);
    if (pSetWindowTheme)
        pSetWindowTheme(hList, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                                                 LVS_EX_HEADERDRAGDROP);
    static const int widths[COLUMNS] = {170, 56, 82, 86, 98, 62, 58, 74, 66,  52,
                                        74,  62, 56, 52, 62, 66, 84, 52, 176, 196};
    std::vector<int> saved;
    {
        std::wstring s = IniStr(L"ColumnWidths") + L",";
        size_t a = 0, b;
        while ((b = s.find(L',', a)) != s.npos) {
            if (b > a)
                saved.push_back(_wtoi(s.substr(a, b - a).c_str()));
            a = b + 1;
        }
    }
    if (saved.size() == 18)
        saved.insert(saved.begin() + 16, S(widths[17]));  // widths stored by 0.16.0, without the photos
    if (saved.size() == 19)
        saved.insert(saved.begin() + 1, S(widths[1]));  // ... and up to 0.25.0, without the safes
    for (int i = 0; i < COLUMNS; i++) {
        int w = saved.size() == (size_t)COLUMNS && saved[i] >= 20 && saved[i] < 2000 ? saved[i] : S(widths[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.pszText = (wchar_t*)L" ";
        c.cx = w;
        ListView_InsertColumn(hList, i, &c);
    }
    HWND head = ListView_GetHeader(hList);
    SetWindowLongPtrW(head, GWL_STYLE, GetWindowLongPtrW(head, GWL_STYLE) | WS_CLIPCHILDREN);
    RECT hr;
    GetClientRect(head, &hr);
    hTick = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_3STATE, S(6),
                            std::max(0, (int)(hr.bottom - S(13)) / 2), S(13), S(13), head, (HMENU)(INT_PTR)ID_TICKALL,
                            g_self, nullptr);
    pSetWindowSubclass(head, HeaderProc, 1, 0);
    for (int k = 0; k < 8; k++)
        hSec[k] = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_SECTION + k);

    // 0: edit vehicles
    hScopeLabel = TCtl(L"STATIC", L"Apply to:", SS_LEFT, 0, 0);
    for (int i = 0; i < 3; i++)
        hScope[i] = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_SCOPE + i, 0);
    hHeadRepair = Head(L"Care and repair", 0);
    hHeadTele = Head(L"Teleport", 0);
    hHeadPaint = Head(L"Change color", 0);
    hWash = TCtl(L"BUTTON", L"Wash and polish", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hRepair = TCtl(L"BUTTON", L"Repair (parts, exhaust, fluids, tires)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hBody = TCtl(L"BUTTON", L"Bodywork and rust", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hFuel = TCtl(L"BUTTON", L"Fill the tank", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hPlates = TCtl(L"BUTTON", L"Replace license plates", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hKm = TCtl(L"BUTTON", L"Set mileage to 0", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hPartsLabel = TCtl(L"STATIC", L"Parts:", SS_LEFT, 0, 0);
    hParts = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_PARTS, 0);
    hPhoto = TCtl(L"BUTTON", L"Take photos", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    Pill(L"Repair now", ID_SEL, 0);
    hZoneLabel = Muted(L"Destination:", 0);
    hZone = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_ZONE, 0);
    Pill(L"Teleport now", ID_TELEPORT, 0);
    hColorLabel = Muted(L"New color:", 0);
    hColor = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_COLOR, 0);
    hColorNote = Muted(L"Not for tuned vehicles. Special colors need a condition of 95 %.", 0);
    Pill(L"Paint now", ID_PAINT, 0);

    // 1: trading and balance
    hTalkLabel = TCtl(L"STATIC", L"Negotiations:", SS_LEFT, 0, 1);
    hTalk = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_TALK, 1);
    hBuying = TCtl(L"BUTTON", L"Buying", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 1);
    hSelling = TCtl(L"BUTTON", L"Selling", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 1);
    hTalkHint =
        Muted(L"Also applies online. The customer agrees within the chosen range.", 1, SS_LEFT | SS_ENDELLIPSIS);
    hSellSite = TCtl(L"BUTTON", L"Sell to customers on site automatically", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 1);
    hSellOnline = TCtl(L"BUTTON", L"Sell to online customers automatically", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 1);
    hHaggleLabel = TCtl(L"STATIC", L"Haggling:", SS_LEFT, 0, 1);
    hHaggle = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_HAGGLE, 1);
    hSellMinLabel = TCtl(L"STATIC", L"Sell from", SS_LEFT, 0, 1);
    hSellMinUnit = TCtl(L"STATIC", L"% of the value", SS_LEFT | SS_NOPREFIX, 0, 1);
    g_sellMin = std::min(std::max(IniInt(L"SellMinimum", 90), 1), 300);
    hSellMin = Ctl(L"EDIT", std::to_wstring(g_sellMin).c_str(), ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_SELLMIN, 1,
                   WS_EX_CLIENTEDGE);
    SendMessageW(hSellMin, EM_SETLIMITTEXT, 3, 0);
    hSellHint = Muted(
        L"Customers who pay less are turned down. Locked vehicles are not sold; leasing requests are left to you.", 1,
        SS_LEFT | SS_ENDELLIPSIS);
    hBalance = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, 1);
    hMoney = Ctl(L"EDIT", L"", ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, ID_MONEY, 1, WS_EX_CLIENTEDGE);
    SendMessageW(hMoney, EM_SETLIMITTEXT, 9, 0);
    SetWindowTextW(hMoney, IniStr(L"Amount").c_str());
    TCtl(L"BUTTON", L"Set balance", BS_OWNERDRAW | WS_TABSTOP, ID_SETMONEY, 1);

    // 2: contracts and offers
    for (int k = 0; k < game::DEALS; k++) {
        hDealName[k] = TCtl(L"STATIC", DEAL_NAMES[k], SS_LEFT, 0, 2);
        hDeal[k] = Ctl(L"STATIC", L"\u2013", SS_LEFT | SS_NOPREFIX, 0, 2);
        TCtl(L"BUTTON", L"\u22121 day", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k, 2);
        TCtl(L"BUTTON", L"+1 day", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k + 1, 2);
        TCtl(L"BUTTON", L"New", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k + 2, 2);
    }
    hHold = TCtl(L"BUTTON", L"Hold the time (open offers do not run out)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_HOLD, 2);

    // 3: player and extras
    hExtraHint = Muted(L"If another mod has the same option, switch it off there.", 3);
    // 4: put up for sale (shown below the first section)
    hSaleHint = Muted(
        L"For the vehicles chosen under \u00ABApply to\u00BB, like the ad on the office computer. The price is the highest one within the color range.",
        4);
    hRangeLabel = TCtl(L"STATIC", L"Price:", SS_LEFT, 0, 4);
    hRange = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_RANGE, 4);
    hFixed = TCtl(L"BUTTON", L"Non-negotiable", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hLeasing = TCtl(L"BUTTON", L"Allow leasing (from level 12)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hOnline =
        TCtl(L"BUTTON", L"Available for online sale (from level 10)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hWarranty = TCtl(L"BUTTON", L"Offer warranty (not for new vehicles)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hSalePark = TCtl(L"BUTTON", L"Move to the front parking if needed", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hSalePhotos = TCtl(L"BUTTON", L"Take photos if there are none", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hShow = TCtl(L"BUTTON", L"Keep the showroom full", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 4);
    hShowLabel[0] = TCtl(L"STATIC", L"Prefer:", SS_LEFT, 0, 4);
    hShowLabel[1] = TCtl(L"STATIC", L"Model:", SS_LEFT, 0, 4);
    hShowLabel[2] = TCtl(L"STATIC", L"Color:", SS_LEFT, 0, 4);
    hShowBy = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWBY, 4);
    hShowModel = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWMODEL, 4);
    hShowColor = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWCOLOR, 4);
    hPrice = Ctl(L"EDIT", L"", ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, ID_PRICE, 4, WS_EX_CLIENTEDGE);
    SendMessageW(hPrice, EM_SETLIMITTEXT, 9, 0);
    SetWindowTextW(hPrice, IniStr(L"SalePrice").c_str());
    Pill(L"Put up for sale", ID_SALE, 4);
    Pill(L"Change ad", ID_EDITAD, 4);
    Pill(L"Take off sale", ID_OFFSALE, 4);
    Pill(L"Load ad", ID_LOADAD, 4);

    // 5: spawn a vehicle (shown below the sales section)
    hSpawnHint = Muted(
        L"The new vehicle belongs to you: condition 100 %, full tank, 0 km. Free of charge; it counts towards the vehicle limit.",
        5, SS_LEFT | SS_ENDELLIPSIS);
    hBrandLabel = TCtl(L"STATIC", L"Brand:", SS_LEFT, 0, 5);
    hModelLabel = TCtl(L"STATIC", L"Model:", SS_LEFT, 0, 5);
    hNewColorLabel = TCtl(L"STATIC", L"Color:", SS_LEFT, 0, 5);
    hNewZoneLabel = TCtl(L"STATIC", L"Destination:", SS_LEFT, 0, 5);
    for (auto& x : {std::make_pair(&hBrand, ID_BRAND), std::make_pair(&hModel, ID_MODEL),
                    std::make_pair(&hNewColor, ID_NEWCOLOR), std::make_pair(&hNewZone, ID_NEWZONE)})
        *x.first = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, x.second, 5);
    {
        std::wstring last = IniStr(L"SpawnModel");
        int select = 0;
        for (int i = 0; i < game::MODEL_COUNT; i++) {
            if (!i || wcscmp(game::MODELS[i].brand, game::MODELS[i - 1].brand))
                SendMessageW(hBrand, CB_ADDSTRING, 0, (LPARAM)game::MODELS[i].brand);
            if (last == game::MODELS[i].name)
                select = i;
        }
        SendMessageW(hBrand, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)game::MODELS[select].brand);
        FillModels(select);
    }
    Pill(L"Spawn now", ID_SPAWN, 5);

    hTrucks = TCtl(L"BUTTON", L"Load and unload delivery trucks at once", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hTablet = TCtl(L"BUTTON", L"Computer and tablet both have all apps", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hEndless = TCtl(L"BUTTON", L"Endless fuel (vehicle you are driving)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hSoap = TCtl(L"BUTTON", L"Stronger washing, waxing and polishing", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hAccel = TCtl(L"BUTTON", L"Full speed at once (on foot)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hOdo =
        TCtl(L"BUTTON", L"Unlimited odometer rollback (needle stays at zero)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_ODO, 3);
    hSafes = TCtl(L"BUTTON", L"Take safes from vehicles into the inventory", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hPicks = TCtl(L"BUTTON", L"Lockpicks do not break", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hUnlock = TCtl(L"BUTTON", L"Pick locks at once (safes and vehicles)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);

    const struct {
        HWND* h;
        const wchar_t *text, *key;
    } lists[] = {{&hRep, L"Reputation:", L"ReputationTimes"},
                 {&hSpeed, L"Walking speed:", L"WalkSpeedTimes"},
                 {&hJump, L"Jump height:", L"JumpHeightTimes"},
                 {&hCrowd, L"Customers:", L"CustomerTimes"},
                 {&hTrip, L"Tow Transporter:", L"TransporterTimes"}};

    for (int i = 0; i < 5; i++) {
        hTimesLabel[i] = TCtl(L"STATIC", lists[i].text, SS_LEFT, 0, 3);
        hTimesX[i] = Ctl(L"STATIC", L"\u00D7", SS_LEFT, 0, 3);
        g_muted.insert(hTimesX[i]);
        Ctl(L"BUTTON", L"\u2212", BS_OWNERDRAW | WS_TABSTOP, ID_STEP + i * 2, 3);
        *lists[i].h = Ctl(L"EDIT", L"", ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_TIMES + i, 3, WS_EX_CLIENTEDGE);
        SendMessageW(*lists[i].h, EM_SETLIMITTEXT, 2, 0);
        Ctl(L"BUTTON", L"+", BS_OWNERDRAW | WS_TABSTOP, ID_STEP + i * 2 + 1, 3);
        SetWindowTextW(*lists[i].h, std::to_wstring(std::min(std::max(IniInt(lists[i].key, 1), 1), 99)).c_str());
    }

    // 6: inventory and storage
    auto edit = [](const wchar_t* text, int id, DWORD st, int most) {
        HWND h = Ctl(L"EDIT", text, st | ES_AUTOHSCROLL | WS_TABSTOP, id, 6, WS_EX_CLIENTEDGE);
        SendMessageW(h, EM_SETLIMITTEXT, most, 0);
        return h;
    };
    Pill(L"Inventory", ID_WHERE, 6);
    Pill(L"Storage", ID_WHERE + 1, 6);
    g_where = IniInt(L"ItemsIn", 0) == 1;
    hItemSearch = edit(L"", ID_ITEMSEARCH, 0, 60);
    hItemCount = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 6);
    g_muted.insert(hItemCount);
    hItemHint = TCtl(
        L"STATIC",
        L"Click a condition or a number in the table to change it. Several rows: select them with Ctrl or Shift, then change one of them.",
        SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 6);
    g_muted.insert(hItemHint);
    hItems =
        Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP | WS_CLIPCHILDREN, ID_ITEMS, 6);
    pSetWindowSubclass(hItems, ItemsProc, 5, 0);
    if (pSetWindowTheme)
        pSetWindowTheme(hItems, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(hItems, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    if (HMODULE cc = GetModuleHandleW(L"comctl32.dll"))
        if (auto make = (HIMAGELIST(WINAPI*)(int, int, UINT, int, int))GetProcAddress(cc, "ImageList_Create"))
            ListView_SetImageList(hItems, make(1, S(28), ILC_COLOR, 1, 1),
                                  LVSIL_SMALL);  // sets the height of the rows; the list deletes it
    for (int i = 0; i < ITEM_COLUMNS; i++) {
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT | LVCF_FMT;
        c.fmt = i < COL_CONDITION ? LVCFMT_LEFT : i == COL_PRICE ? LVCFMT_RIGHT : LVCFMT_CENTER;
        c.pszText = (wchar_t*)L" ";
        c.cx = S(100);
        ListView_InsertColumn(hItems, i, &c);
    }
    static const wchar_t* const words[4] = {L"New item:", L"Number:", L"Condition:", nullptr};
    for (int i = 0; i < 4; i++)
        hItemText[i] = words[i] ? TCtl(L"STATIC", words[i], SS_LEFT, 0, 6) : Ctl(L"STATIC", L"%", SS_LEFT, 0, 6);
    hNewKind = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_NEWKIND, 6);
    hNewItem = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_NEWITEM, 6);
    hNewNum = edit(L"1", 0, ES_NUMBER | ES_CENTER, 3);
    hNewCond = edit(L"100", 0, ES_NUMBER | ES_CENTER, 3);
    Pill(L"Add", ID_ITEMADD, 6);

    // 7: activity and sale queue (shown below the table)
    hActs =
        Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER | WS_BORDER | WS_TABSTOP, ID_ACTS, 7);
    hLog = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER | WS_BORDER | WS_TABSTOP, ID_LOG, 7);
    for (HWND h : {hActs, hLog}) {
        if (pSetWindowTheme)
            pSetWindowTheme(h, L"Explorer", nullptr);
        ListView_SetExtendedListViewStyle(h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP |
                                                 LVS_EX_LABELTIP);
    }
    for (int i = 0; i < 5; i++) {
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.pszText = (wchar_t*)L" ";
        c.cx = S(58);
        ListView_InsertColumn(i < 3 ? hActs : hLog, i < 3 ? i : i - 3, &c);
    }
    Pill(L"Remove from the queue", ID_QDROP, 7);
    Pill(L"Put first", ID_QFIRST, 7);
    Pill(L"Pause queue", ID_QPAUSE, 7);

    // Status bar
    hStatus = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, -1, 0, g_bar);
    hBar = Ctl(PROGRESS_CLASSW, L"", 0, 0, -1, 0, g_bar);
    ShowWindow(hBar, SW_HIDE);
    hCancel = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_CANCEL_JOB, -1, 0, g_bar);
    g_texts.push_back({hCancel, L"Cancel"});
    ShowWindow(hCancel, SW_HIDE);

    {
        std::wstring by = IniStr(L"SortBy") + L"|", down = IniStr(L"SortDown");
        size_t a = 0, b;
        while ((b = by.find(L'|', a)) != by.npos) {
            for (int i = 0; i < COLUMNS; i++)
                if (by.substr(a, b - a) == TITLES[i])
                    g_sort.push_back({i, g_sort.size() < down.size() && down[g_sort.size()] == L'1'});
            a = b + 1;
        }
    }
    g_scope = std::min(std::max(IniInt(L"Scope", 0), 0), 2);
    for (int k = 0; k < 8; k++)
        g_open[k] = IniInt((L"Open" + std::to_wstring(k)).c_str(), k == 0 || k == 4 || k == 7) != 0;

    const struct {
        HWND h;
        const wchar_t* key;
        int def;
    } boxes[] = {{hWash, L"Wash", 1},
                 {hBody, L"Body", 1},
                 {hRepair, L"Repair", 1},
                 {hPlates, L"Plates", 1},
                 {hFuel, L"Fuel", 1},
                 {hPhoto, L"Photos", 0},
                 {hKm, L"Mileage", 0},
                 {hOdo, L"UnlimitedOdometer", 0},
                 {hEndless, L"EndlessFuel", 0},
                 {hSoap, L"StrongWash", 0},
                 {hAccel, L"InstantAcceleration", 0},
                 {hHold, L"HoldOffers", 0},
                 {hTablet, L"TabletApps", 1},
                 {hSafes, L"TakeSafes", 0},
                 {hPicks, L"KeepLockpicks", 0},
                 {hUnlock, L"InstantUnlock", 0},
                 {hTrucks, L"UnloadTrucks", 0},
                 {hShow, L"KeepShowroomFull", 0},
                 {hSellSite, L"SellOnSite", 0},
                 {hSellOnline, L"SellOnline", 0},
                 {hBuying, L"NegotiateBuying", 1},
                 {hSelling, L"NegotiateSelling", 1},
                 {hFixed, L"SaleFixed", 0},
                 {hLeasing, L"SaleLeasing", 0},
                 {hOnline, L"SaleOnline", 0},
                 {hWarranty, L"SaleWarranty", 0},
                 {hSalePark, L"SaleParking", 1},
                 {hSalePhotos, L"SalePhotos", 1}};

    for (auto& b : boxes)
        SendMessageW(b.h, BM_SETCHECK, IniInt(b.key, b.def) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)L"");
    std::wstring lang = IniStr(L"Language");
    int sel = 0;
    for (int i = 0; i < LANG_COUNT; i++) {
        SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)LANGS[i].name);
        if (lang == LANGS[i].code)
            sel = i + 1;
    }
    SendMessageW(hLang, CB_SETCURSEL, sel, 0);
    Layout();
}

// Switches every option off, so that the game behaves as without the mod. What was already changed in the save stays.
static void ResetAll() {
    int a = MessageBoxW(
        g_wnd,
        T(L"Switch off all options, so that the game runs as without the mod?\n\nVehicles that were already repaired, painted or moved, the balance and changed contracts stay as they are.")
            .c_str(),
        T(L"Reset all").c_str(), MB_OKCANCEL | MB_ICONQUESTION);
    if (a != IDOK)
        return;
    for (HWND h : {hOdo, hEndless, hSoap, hAccel, hHold, hTablet, hTrucks, hSafes, hPicks, hUnlock, hSellSite,
                   hSellOnline, hShow, hPhoto, hKm})
        SendMessageW(h, BM_SETCHECK, BST_UNCHECKED, 0);
    for (HWND h : {hWash, hBody, hRepair, hPlates, hFuel})
        SendMessageW(h, BM_SETCHECK, BST_CHECKED, 0);
    for (HWND h : {hRep, hSpeed, hJump, hCrowd, hTrip})
        SetWindowTextW(h, L"1");
    for (int& t : g_times)
        t = 1;
    g_typed = 0;
    SendMessageW(hTalk, CB_SETCURSEL, 0, 0);
    IniSet(L"Negotiation", L"0");
    SendMessageW(hParts, CB_SETCURSEL, 0, 0);
    IniSet(L"Parts", L"0");
    if (!g_places.empty())
        SetPaused(true);
    SaveSettings();
    bool ok = RunOnMain([] { game::ExtrasOff(); });
    Log("All options reset%s", ok ? "" : " (game not responding)");
    Status(T(ok ? L"All options are off. The game runs as without the mod."
                : L"All options are off. The game is not responding right now and takes this over later."));
}

static void SaveColumns() {
    std::wstring s;
    for (int i = 0; i < COLUMNS; i++)
        s += (i ? L"," : L"") + std::to_wstring(ListView_GetColumnWidth(hList, i));
    IniSet(L"ColumnWidths", s);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE:
        g_wnd = h;
        g_content = CreateWindowExW(WS_EX_CONTROLPARENT, L"CDSTrainerPanel", L"",
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN, 0, 0, 10, 10, h, nullptr,
                                    g_self, nullptr);
        g_bar = CreateWindowExW(WS_EX_CONTROLPARENT, L"CDSTrainerPanel", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                0, 0, 10, 10, h, nullptr, g_self, nullptr);
        CreateControls();
        SetTimer(h, TM_AFTER, 100, nullptr);
        SetTimer(h, TM_POLL, 300, nullptr);
        SetTimer(h, TM_APPS, 100, nullptr);
        return 0;
    case WM_SIZE:
        Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        int w = S(970), ht = S(520);
        if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
            w = std::min(w, (int)(mi.rcWork.right - mi.rcWork.left));
            ht = std::min(ht, (int)(mi.rcWork.bottom - mi.rcWork.top));
        }
        mm->ptMinTrackSize = {w, ht};
        return 0;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp;
        if (d->hwndItem != hLegend && d->hwndItem != hSpaces) {
            DrawButton(d);
            return TRUE;
        }
        FillRect(d->hDC, &d->rcItem, g_cardBrush);
        if (d->hwndItem == hSpaces)
            Spaces(d->hDC, d->rcItem.right, true);
        else
            Legend(d->hDC, d->rcItem.right, true);
        return TRUE;
    }
    case WM_TIMER:
        if (g_closing && !g_shooting) {
            g_closing = false;
            PostMessageW(h, WM_CLOSE, 0, 0);
            return 0;
        }
        if (wp == TM_STEP)
            Step();
        else if (wp == TM_NEXT) {
            KillTimer(h, TM_NEXT);
            NextJob();
        } else if (wp == TM_POLL) {
            if (!g_first)
                Poll();
        } else if (wp == TM_APPS) {  // independent of running jobs
            static DWORD next;
            if (g_first || !IsOn(hTablet) || (int)(GetTickCount() - next) < 0)
                return 0;
            if (!RunOnMain([] { game::AppsTick(); }, 300))
                next = GetTickCount() + 3000;  // main menu or loading: check less often
        } else if (wp == TM_AFTER) {
            KillTimer(h, TM_AFTER);
            if (g_busy)
                return 0;
            if (g_first) {
                ApplyLanguage();
                Status(T(L"Reading vehicles \u2026"));
                g_first = false;
                Refresh();
                return 0;
            }
            std::vector<std::wstring> ids;
            ids.swap(g_scoreIds);
            if (!ids.empty())
                RunOnMain([&] {
                    for (auto& i : ids)
                        game::ScoreCheck(i, false);
                });
            Refresh(true);
        }
        if (wp != TM_APPS && !g_first)
            ShowActivity();
        return 0;
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        if (n->hwndFrom == hItems && n->code == LVN_COLUMNCLICK) {
            int c = ((NMLISTVIEW*)lp)->iSubItem;
            if (c == COL_DELETE)
                return 0;
            g_itemDown = c == g_itemSort && !g_itemDown;
            g_itemSort = c;
            ItemHeaders();
            FillItems();
            return 0;
        }
        if (n->hwndFrom == hItems && n->code == LVN_KEYDOWN && ((NMLVKEYDOWN*)lp)->wVKey == VK_DELETE) {
            DeleteItems(ChosenItems());
            return 0;
        }
        if (n->hwndFrom == hItems && n->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)lp;
            DWORD st = d->nmcd.dwDrawStage;
            if (st == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (st == CDDS_ITEMPREPAINT) {
                bool chosen = ListView_GetItemState(hItems, d->nmcd.dwItemSpec, LVIS_SELECTED);
                d->nmcd.uItemState &= ~(CDIS_SELECTED | CDIS_FOCUS | CDIS_HOT);  // one color for the whole row
                d->clrText = C_TEXT;
                d->clrTextBk = chosen ? C_DOWN : d->nmcd.dwItemSpec % 2 ? C_ROW : C_CARD;
                return CDRF_NOTIFYSUBITEMDRAW;
            }
            if (st == (CDDS_ITEMPREPAINT | CDDS_SUBITEM) &&
                (d->iSubItem == COL_CONDITION || d->iSubItem == COL_NUMBER || d->iSubItem == COL_DELETE))
                return DrawItemCell(d);
            return CDRF_DODEFAULT;
        }
        if (n->hwndFrom == hActs) {
            if (n->code == LVN_ITEMCHANGED)
                ShowActButtons();
            if (n->code == LVN_KEYDOWN && ((NMLVKEYDOWN*)lp)->wVKey == VK_DELETE) {
                DropWaiting();
                ShowActivity();
            }
            if (n->code == NM_CUSTOMDRAW) {
                NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)lp;
                if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                    size_t i = d->nmcd.dwItemSpec;
                    int k = i < g_acts.size() ? g_acts[i].kind : (int)ACT_READY;
                    d->clrText = k == ACT_NOW                     ? C_NEW
                                 : k == ACT_NEXT || k == ACT_PLAN ? C_TEXT
                                 : k == ACT_WAITING               ? C_WAIT
                                                                  : C_MUTED;
                }
            }
            return 0;
        }
        if (n->hwndFrom != hList)
            break;
        if (n->code == LVN_ITEMCHANGING) {  // locked vehicles cannot be ticked
            NMLISTVIEW* v = (NMLISTVIEW*)lp;
            if (!g_filling && (v->uChanged & LVIF_STATE) && ((v->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2 &&
                v->iItem >= 0 && v->iItem < (int)g_rows.size() && !Tickable(g_snap.cars[g_rows[v->iItem]])) {
                Status(T(L"This vehicle is not touched: ") + StateText(g_snap.cars[g_rows[v->iItem]]));
                return TRUE;
            }
        }
        if (n->code == LVN_ITEMCHANGED && !g_filling && (((NMLISTVIEW*)lp)->uChanged & LVIF_STATE))
            ShowTicks();
        if (n->code == NM_RCLICK) {
            LockMenu((int)((NMITEMACTIVATE*)lp)->iItem);
            return 0;
        }
        if (n->code == LVN_COLUMNCLICK) {
            SortBy(((NMLISTVIEW*)lp)->iSubItem, GetKeyState(VK_SHIFT) < 0);
            return 0;
        }
        if (n->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)lp;
            if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                size_t i = d->nmcd.dwItemSpec;
                bool fresh = i < g_rows.size() && g_snap.cars[g_rows[i]].fresh;
                int l = i < g_rows.size() ? g_snap.cars[g_rows[i]].lock : game::L_FREE;
                bool job = i < g_rows.size() && g_job.count(g_snap.cars[g_rows[i]].id);
                d->clrText = job                     ? C_LOCKED
                             : l == game::L_FOR_SALE ? C_SALE
                             : l == game::L_WAITING  ? C_WAIT
                             : l == game::L_BY_USER  ? C_OWN
                             : l != game::L_FREE     ? C_LOCKED
                             : fresh                 ? C_NEW
                                                     : C_TEXT;
                d->clrTextBk = i % 2 ? C_ROW : C_CARD;
                return CDRF_DODEFAULT;
            }
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (HIWORD(wp) == BN_DOUBLECLICKED)
            for (int k : {(int)ID_SEL, (int)ID_SALE, (int)ID_EDITAD, (int)ID_OFFSALE, (int)ID_TELEPORT, (int)ID_PAINT,
                          (int)ID_SPAWN})
                if (id == k)
                    return 0;  // a double click starts only one job
        switch (id) {
        case ID_RESET:
            ResetAll();
            break;
        case ID_DIAG:
            RunDiagnostics();
            break;
        case ID_RELOAD:
            Status(T(L"Reloading mod \u2026"));
            g_api->RequestReload();
            break;
        case ID_SEL:
            StartRepair();
            break;
        case ID_SALE:
            StartSale(SALE_NEW);
            break;
        case ID_EDITAD:
            StartSale(SALE_EDIT);
            break;
        case ID_OFFSALE:
            StartSale(SALE_REMOVE);
            break;
        case ID_LOADAD:
            LoadAd();
            break;
        case ID_WORN:
            TickWorn();
            break;
        case ID_PRICE:
            if (HIWORD(wp) == EN_KILLFOCUS) {
                wchar_t t[16] = L"";
                GetWindowTextW(hPrice, t, 16);
                IniSet(L"SalePrice", t);
            }
            break;
        case ID_SALEOPT:
            SaveSettings();
            break;
        case ID_RANGE:  // moving an open list would disturb it: arrange the window once it is closed
            if (HIWORD(wp) == CBN_SELCHANGE)
                IniSet(L"SaleRange", std::to_wstring(SendMessageW(hRange, CB_GETCURSEL, 0, 0)));
            if (HIWORD(wp) == CBN_CLOSEUP ||
                (HIWORD(wp) == CBN_SELCHANGE && !SendMessageW(hRange, CB_GETDROPPEDSTATE, 0, 0)))
                Layout();
            break;
        case ID_FILTER:
            if (HIWORD(wp) == CBN_SELCHANGE)
                Fill(Checked());
            break;
        case ID_SEARCH:
            if (HIWORD(wp) == EN_CHANGE)
                Fill(Checked());
            break;
        case ID_CLEAR:
            SendMessageW(hFilter, CB_SETCURSEL, 0, 0);
            SetWindowTextW(hSearch, L"");
            Fill(Checked());
            SetFocus(hSearch);
            break;
        case IDCANCEL:
            if (GetFocus() == hSearch)
                SetWindowTextW(hSearch, L"");
            break;
        case ID_WHERE:
        case ID_WHERE + 1:
            ChooseWhere(id - ID_WHERE);
            break;
        case ID_ITEMSEARCH:
            if (HIWORD(wp) == EN_CHANGE)
                FillItems();
            break;
        case ID_NEWKIND:
            if (HIWORD(wp) == CBN_SELCHANGE)
                FillNewItems();
            break;
        case ID_ITEMADD:
            AddItem();
            break;
        case ID_SHOWMODEL:
            if (HIWORD(wp) == CBN_DROPDOWN)
                FillShowModels();
            else if (HIWORD(wp) == CBN_SELCHANGE)
                ShowChanged();
            break;
        case ID_SHOWBY:
        case ID_SHOWCOLOR:
            if (HIWORD(wp) == CBN_SELCHANGE)
                ShowChanged();
            break;
        case ID_TELEPORT:
            StartTeleport();
            break;
        case ID_SPAWN:
            StartSpawn();
            break;
        case ID_BRAND:
        case ID_MODEL:
            if (HIWORD(wp) != CBN_SELCHANGE)
                break;
            if (id == ID_BRAND)
                FillModels(-1);
            if (int m = SpawnModel(); m >= 0)
                IniSet(L"SpawnModel", game::MODELS[m].name);
            Redraw(hSec[5]);
            break;
        case ID_NEWCOLOR:
            if (HIWORD(wp) == CBN_SELCHANGE)
                IniSet(L"SpawnColor", std::to_wstring(SendMessageW(hNewColor, CB_GETCURSEL, 0, 0)));
            break;
        case ID_NEWZONE:
            if (int i = (int)SendMessageW(hNewZone, CB_GETCURSEL, 0, 0);
                HIWORD(wp) == CBN_SELCHANGE && i >= 0 && i < (int)g_newZones.size())
                IniSet(L"SpawnTarget", std::to_wstring(g_newZones[i]));
            break;
        case ID_PAINT:
            StartPaint();
            break;
        case ID_SCOPE:
        case ID_SCOPE + 1:
        case ID_SCOPE + 2:
            g_scope = id - ID_SCOPE;
            IniSet(L"Scope", std::to_wstring(g_scope));
            break;
        case ID_SECTION:
        case ID_SECTION + 1:
        case ID_SECTION + 2:
        case ID_SECTION + 3:
        case ID_SECTION + 4:
        case ID_SECTION + 5:
        case ID_SECTION + 6:
        case ID_SECTION + 7: {
            int k = id - ID_SECTION;
            CloseCell(false);
            g_open[k] = !g_open[k];
            IniSet((L"Open" + std::to_wstring(k)).c_str(), std::to_wstring(g_open[k]));
            Layout();
            break;
        }
        case ID_TICKALL:
            TickAll(SendMessageW(hTick, BM_GETCHECK, 0, 0) != BST_CHECKED);
            break;
        case ID_COLOR:
            if (HIWORD(wp) == CBN_SELCHANGE)
                IniSet(L"Color", std::to_wstring(SendMessageW(hColor, CB_GETCURSEL, 0, 0)));
            break;
        case ID_HAGGLE:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                SaveSettings();
                ShowSellHint();
            }
            break;
        case ID_TALK:
            if (HIWORD(wp) == CBN_SELCHANGE)
                IniSet(L"Negotiation", std::to_wstring(SendMessageW(hTalk, CB_GETCURSEL, 0, 0)));
            break;
        case ID_ZONE:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int i = (int)SendMessageW(hZone, CB_GETCURSEL, 0, 0);
                if (i >= 0 && i < (int)g_zones.size())
                    IniSet(L"TeleportTarget", std::to_wstring(g_zones[i]));
            }
            break;
        case ID_CANCEL_JOB:
            if (!g_busy)
                break;
            if (g_saleAuto)
                SetPaused(true);
            Finish(L"Cancelled");
            break;  // otherwise the queue would start again at once
        case ID_QDROP:
            DropWaiting();
            break;
        case ID_QFIRST:
            FirstWaiting();
            break;
        case ID_QPAUSE:
            SetPaused(!g_paused);
            Status(T(g_paused ? L"The sale queue is paused." : L"The sale queue continues."));
            break;
        case ID_CHECK:
        case ID_ODO:
        case ID_HOLD:
        case ID_AUTO:
            SaveSettings();
            if (id == ID_AUTO)
                RedrawHeads();
            break;
        case ID_SELLMIN:
            if (HIWORD(wp) == EN_CHANGE)
                g_typed = GetTickCount();
            break;
        case ID_EXTRA:
            if (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == CBN_SELCHANGE)
                SaveSettings();
            break;
        case ID_TIMES:
        case ID_TIMES + 1:
        case ID_TIMES + 2:
        case ID_TIMES + 3:
        case ID_TIMES + 4:
            g_typed = GetTickCount();
            if (HIWORD(wp) == EN_KILLFOCUS) {  // an empty field or 0 becomes 1
                HWND e = (HWND)lp;
                wchar_t t[8] = L"";
                GetWindowTextW(e, t, 8);
                std::wstring v = std::to_wstring(Times(e));
                if (v != t)
                    SetWindowTextW(e, v.c_str());
                SaveSettings();
            }
            break;
        case ID_STEP:
        case ID_STEP + 1:
        case ID_STEP + 2:
        case ID_STEP + 3:
        case ID_STEP + 4:
        case ID_STEP + 5:
        case ID_STEP + 6:
        case ID_STEP + 7:
        case ID_STEP + 8:
        case ID_STEP + 9: {
            int k = id - ID_STEP;
            HWND e = GetDlgItem(g_content, ID_TIMES + k / 2);
            SetWindowTextW(e, std::to_wstring(std::min(std::max(Times(e) + (k % 2 ? 1 : -1), 1), 99)).c_str());
            SaveSettings();
            g_times[k / 2] = Times(e);
            break;
        }
        case ID_PARTS:
            if (HIWORD(wp) == CBN_SELCHANGE)
                IniSet(L"Parts", std::to_wstring(SendMessageW(hParts, CB_GETCURSEL, 0, 0)));
            break;
        case ID_MONEY:
            if (HIWORD(wp) == EN_KILLFOCUS) {
                wchar_t t[32] = L"";
                GetWindowTextW(hMoney, t, 32);
                IniSet(L"Amount", t);
            }
            break;
        case ID_SETMONEY:
            ChangeBalance();
            break;
        case ID_DEAL ... ID_DEAL + 3 * game::DEALS - 1: {
            int k = id - ID_DEAL;
            ChangeDeal(k / 3, k % 3 == 0 ? -1 : k % 3 == 1 ? 1 : 0);
            break;
        }
        case IDOK:
            if (GetFocus() == hLimit)
                TickWorn();
            else if (GetFocus() == hMoney)
                ChangeBalance();
            break;
        case ID_LANG:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int s = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
                IniSet(L"Language", s > 0 ? LANGS[s - 1].code : L"auto");
                ApplyLanguage();
                Refresh();
            }
            break;
        }
        RedrawHeads();
        if (!g_first)
            ShowActivity();
        return 0;
    }
    // Closing the window ends the mod; the loader stays in the game, and starting CDSTrainer.exe again loads the mod
    // anew.
    case WM_CLOSE:
        g_plans.clear();
        if (g_shooting) {
            g_closing = true;
            Finish(L"Cancelled");
            return 0;
        }  // the vehicle returns from the studio first, see WM_TIMER
        Log("Window closed");
        [[fallthrough]];
    case WM_TRAINER_STOP: {
        SaveSettings();
        SaveColumns();
        if (g_shooting)
            RunOnMain([] { game::PhotoAbort(); }, 2000);
        RunOnMain([] { game::ExtrasOff(); }, 2000);
        RECT r;
        if (!IsIconic(h) && !IsZoomed(h) && GetWindowRect(h, &r)) {
            g_api->winX = r.left;
            g_api->winY = r.top;
        }
        DestroyWindow(h);
        return 0;
    }
    case WM_EXITSIZEMOVE: {  // the window was moved or resized
        RECT r;
        if (!IsIconic(h) && !IsZoomed(h) && GetWindowRect(h, &r)) {
            IniSet(L"WindowX", std::to_wstring(r.left));
            IniSet(L"WindowY", std::to_wstring(r.top));
            IniSet(L"WindowW", std::to_wstring(r.right - r.left));
            IniSet(L"WindowH", std::to_wstring(r.bottom - r.top));
        }
        return 0;
    }
    case WM_DESTROY:
        for (int t : {TM_STEP, TM_AFTER, TM_POLL, TM_APPS, TM_NEXT})
            KillTimer(h, t);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

// The game may not use the modern look for its own windows. An activation context gives this thread version 6 of the
// common controls, which draws buttons, check boxes and lists like current Windows; the manifest is a resource of this
// DLL.
static DWORD WINAPI UiThread(LPVOID ready) {
    wchar_t self[MAX_PATH] = L"";
    GetModuleFileNameW(g_self, self, MAX_PATH);
    ACTCTXW ac{};
    ac.cbSize = sizeof(ac);
    ac.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    ac.hModule = g_self;
    ac.lpSource = self;
    ac.lpResourceName = MAKEINTRESOURCEW(2);
    HANDLE actx = CreateActCtxW(&ac);
    ULONG_PTR cookie = 0;
    if (actx != INVALID_HANDLE_VALUE)
        ActivateActCtx(actx, &cookie);
    else
        Log("modern look not available (%lu)", GetLastError());
    HMODULE cc = LoadLibraryW(L"comctl32.dll"), ux = LoadLibraryW(L"uxtheme.dll");
    auto icc = (BOOL(WINAPI*)(const INITCOMMONCONTROLSEX*))GetProcAddress(cc, "InitCommonControlsEx");
    pSetWindowSubclass = (decltype(pSetWindowSubclass))GetProcAddress(cc, "SetWindowSubclass");
    pRemoveWindowSubclass = (decltype(pRemoveWindowSubclass))GetProcAddress(cc, "RemoveWindowSubclass");
    pDefSubclassProc = (decltype(pDefSubclassProc))GetProcAddress(cc, "DefSubclassProc");
    if (ux)
        pSetWindowTheme = (decltype(pSetWindowTheme))GetProcAddress(ux, "SetWindowTheme");
    INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    if (icc)
        icc(&ic);
    {
        HDC dc = GetDC(nullptr);
        g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(nullptr, dc);
    }
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    g_font = CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    g_fontBold = CreateFontIndirectW(&lf);
    lf.lfHeight = lf.lfHeight * 5 / 4;
    g_fontSec = CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 2;
    g_fontTitle = CreateFontIndirectW(&lf);
    g_bgBrush = CreateSolidBrush(C_BG);
    g_cardBrush = CreateSolidBrush(C_CARD);
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_self;
    wc.lpszClassName = L"CDSTrainerWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = g_bgBrush;
    RegisterClassW(&wc);
    WNDCLASSW pc{};
    pc.lpfnWndProc = PanelProc;
    pc.hInstance = g_self;
    pc.lpszClassName = L"CDSTrainerPanel";
    pc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&pc);
    DWORD st = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    int cw = std::max(IniInt(L"WindowW", S(1480)), S(880)), ch = std::max(IniInt(L"WindowH", S(1000)), S(520));
    if (!IniStr(L"WindowX").empty()) {  // last position, unless that screen is gone
        int x = IniInt(L"WindowX", 80), y = IniInt(L"WindowY", 80);
        RECT bar{x, y, x + cw, y + 40};
        if (MonitorFromRect(&bar, MONITOR_DEFAULTTONULL)) {
            g_api->winX = x;
            g_api->winY = y;
        }
    }
    {  // never larger than the screen, and the whole window on it
        RECT at{g_api->winX, g_api->winY, g_api->winX + cw, g_api->winY + ch};
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromRect(&at, MONITOR_DEFAULTTONEAREST), &mi)) {
            RECT& w = mi.rcWork;
            cw = std::min(cw, (int)(w.right - w.left));
            ch = std::min(ch, (int)(w.bottom - w.top));
            g_api->winX = std::max((int)w.left, std::min((int)g_api->winX, (int)w.right - cw));
            g_api->winY = std::max((int)w.top, std::min((int)g_api->winY, (int)w.bottom - ch));
        }
    }
    HWND w = CreateWindowExW(0, L"CDSTrainerWnd", L"Car Dealer Simulator Trainer", st, g_api->winX, g_api->winY, cw, ch,
                             nullptr, nullptr, g_self, nullptr);
    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    SetEvent((HANDLE)ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
        if (m.message == WM_KEYDOWN && m.wParam == L'F' && GetKeyState(VK_CONTROL) < 0) {
            SetFocus(hSearch);
            SendMessageW(hSearch, EM_SETSEL, 0, -1);
        } else if (!IsDialogMessageW(w, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    UnregisterClassW(L"CDSTrainerWnd", g_self);
    UnregisterClassW(L"CDSTrainerPanel", g_self);
    for (HGDIOBJ o : {(HGDIOBJ)g_font, (HGDIOBJ)g_fontBold, (HGDIOBJ)g_fontSec, (HGDIOBJ)g_fontTitle,
                      (HGDIOBJ)g_bgBrush, (HGDIOBJ)g_cardBrush})
        DeleteObject(o);
    if (actx != INVALID_HANDLE_VALUE) {
        DeactivateActCtx(0, cookie);
        ReleaseActCtx(actx);
    }
    return 0;
}

extern "C" __declspec(dllexport) bool CoreStart(LoaderApi* api) {
    if (!api || api->version != CDSTRAINER_LOADER_API_VERSION)
        return false;
    g_api = api;
    game::Log = Log;
    swprintf(g_logPath, MAX_PATH + 32, L"%lsCDSTrainer.log", api->dir);
    FindSettings(api->dir);
    g_lastId = IniStr(L"LastVehicle");
    LoadPending();
    LoadOwn();
    LoadQueue();
    Log("Mod %ls started", VERSION);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready, 0, nullptr);
    WaitForSingleObject(ready, 10000);
    CloseHandle(ready);
    return g_uiThread != nullptr;
}

extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread)
        return true;
    PostMessageW(g_wnd, WM_TRAINER_STOP, 0, 0);
    if (WaitForSingleObject(g_uiThread, 30000) != WAIT_OBJECT_0) {
        Log("Mod does not respond, the old version stays in memory");
        return false;
    }
    CloseHandle(g_uiThread);
    g_uiThread = nullptr;
    Log("Mod unloaded");
    return true;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
