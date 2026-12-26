#include "ui/vehicle_table.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/job_state.h"
#include "core/jobs.h"
#include "core/polling.h"
#include "core/sale_queue.h"
#include "core/settings.h"
#include "core/vehicle_locks.h"
#include "game/snapshot.h"
#include "game/vehicles.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/format.h"
#include "ui/status.h"
#include "ui/zone_lists.h"

VehicleTable g_table;

static std::set<std::wstring> g_hiddenTicks;  // ticks of vehicles that the search or the filter hides; they come back
                                              // with them, but nothing is done to them

std::wstring NameById(const std::wstring& id) {
    for (auto& c : g_table.snapshot.cars)
        if (c.id == id)
            return c.name;
    return L"";
}

bool InGarage(const std::wstring& id) {
    for (auto& c : g_table.snapshot.cars)
        if (c.id == id)
            return c.garage;
    return false;
}

void ShowCurrent() {  // shown on the third choice of "Apply to"
    static std::wstring shown;
    std::wstring s = (g_current.sitting ? L"1" : L"0") + g_current.id + NameById(g_current.id);
    if (s != shown) {
        shown = s;
        if (g_editControls.scope[2])
            InvalidateRect(g_editControls.scope[2], nullptr, FALSE);
    }
}

std::set<std::wstring> Chosen() {  // the ticked vehicles in the list
    std::set<std::wstring> r;
    for (int i = 0; i < ListView_GetItemCount(g_listControls.table) && i < (int)g_table.rows.size(); i++)
        if (ListView_GetCheckState(g_listControls.table, i))
            r.insert(g_table.snapshot.cars[g_table.rows[i]].id);
    return r;
}

std::set<std::wstring> Checked() {
    std::set<std::wstring> r = Chosen();
    r.insert(g_hiddenTicks.begin(), g_hiddenTicks.end());
    return r;
}

std::wstring ZoneName(int z) {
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

std::wstring StateText(const game::Car& c) {
    if (g_run.ids.count(c.id))
        return T(L"in the current job");
    if (auto q = g_saleQueue.places.find(c.id); q != g_saleQueue.places.end() && c.lock != game::L_FOR_SALE)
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
    auto res = g_run.results.find(c.id);
    if (res != g_run.results.end())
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

void ShowTicks() {  // the check box in the table header: none, some or all
    int can = 0, on = 0, any = 0, sale = 0;
    for (int i = 0; i < ListView_GetItemCount(g_listControls.table) && i < (int)g_table.rows.size(); i++) {
        const game::Car& c = g_table.snapshot.cars[g_table.rows[i]];
        bool t = ListView_GetCheckState(g_listControls.table, i),
             all = Tickable(c) && c.lock == game::L_FREE && !c.service;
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
    if ((WPARAM)SendMessageW(g_listControls.tickAll, BM_GETCHECK, 0, 0) != s)
        SendMessageW(g_listControls.tickAll, BM_SETCHECK, s, 0);
    int garage = 0, free = 0;
    for (auto& c : g_table.snapshot.cars) {
        garage += c.garage;
        free += c.lock == game::L_FREE;
    }
    std::wstring t = T(L"{0} vehicles \u00B7 {1} editable \u00B7 {2} in the underground garage \u00B7 {3} ticked",
                       {std::to_wstring(g_table.snapshot.cars.size()), std::to_wstring(free), std::to_wstring(garage),
                        std::to_wstring(any)});
    if (g_table.rows.size() != g_table.snapshot.cars.size())
        t = T(L"{0} of {1} found",
              {std::to_wstring(g_table.rows.size()), std::to_wstring(g_table.snapshot.cars.size())}) +
            L" \u00B7 " + T(L"{0} ticked", {std::to_wstring(any)}) +
            (g_hiddenTicks.empty() ? L""
                                   : T(L" (+ {0} hidden, not included)", {std::to_wstring(g_hiddenTicks.size())}));
    wchar_t old[256] = L"";
    GetWindowTextW(g_listControls.count, old, 256);
    if (t != old)
        SetWindowTextW(g_listControls.count, t.c_str());
    RedrawHeads();
}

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
        return g_saleQueue.places.count(c.id) > 0;
    }
    return true;
}

static void ApplySearch(const std::set<std::wstring>& keep) {
    wchar_t t[64] = L"";
    if (g_listControls.search)
        GetWindowTextW(g_listControls.search, t, 64);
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
    int filter = g_listControls.filter ? (int)SendMessageW(g_listControls.filter, CB_GETCURSEL, 0, 0) : 0;
    g_table.rows.clear();
    g_hiddenTicks.clear();
    for (size_t i = 0; i < g_table.snapshot.cars.size(); i++) {
        const game::Car& c = g_table.snapshot.cars[i];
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
            g_table.rows.push_back((int)i);
        else if (Tickable(c) && keep.count(c.id))
            g_hiddenTicks.insert(c.id);
    }
}

void Fill(const std::set<std::wstring>& keep) {
    g_table.filling = true;
    ApplySearch(keep);
    bool recolor = false;
    int n = (int)g_table.rows.size(), have = ListView_GetItemCount(g_listControls.table);
    while (have > n)
        ListView_DeleteItem(g_listControls.table, --have);
    for (int i = 0; i < n; i++) {
        const game::Car& c = g_table.snapshot.cars[g_table.rows[i]];
        std::wstring cols[COLUMNS];
        RowText(c, cols);
        if (i >= have) {
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = i;
            it.pszText = (wchar_t*)L"";
            ListView_InsertItem(g_listControls.table, &it);
        }
        for (int k = 0; k < COLUMNS; k++) {
            wchar_t old[256] = L"";
            ListView_GetItemText(g_listControls.table, i, k, old, 256);
            if (cols[k] != old)
                ListView_SetItemText(g_listControls.table, i, k, (wchar_t*)cols[k].c_str());
        }
        BOOL on = Tickable(c) && keep.count(c.id);
        if (!!ListView_GetCheckState(g_listControls.table, i) != !!on)
            ListView_SetCheckState(g_listControls.table, i, on);
        LPARAM lock = c.lock + (c.fresh ? 100 : 0) + (g_run.ids.count(c.id) ? 1000 : 0);
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = i;
        ListView_GetItem(g_listControls.table, &it);
        if (it.lParam != lock) {
            it.lParam = lock;
            ListView_SetItem(g_listControls.table, &it);
            recolor = true;
        }
    }
    g_table.filling = false;
    if (recolor)
        InvalidateRect(g_listControls.table, nullptr, FALSE);
    ShowTicks();
}

static std::wstring SortMark(int column) {
    for (size_t k = 0; k < g_table.sort.size(); k++)
        if (g_table.sort[k].column == column)
            return (g_table.sort[k].down ? L"\u2193" : L"\u2191") +
                   (g_table.sort.size() > 1 ? std::to_wstring(k + 1) : L"") + L" ";
    return L"";
}

void SetHeaders() {
    for (int i = 0; i < COLUMNS; i++) {
        std::wstring t = (i ? L"" : L"       ") + SortMark(i) + T(TITLES[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (wchar_t*)t.c_str();
        ListView_SetColumn(g_listControls.table, i, &c);
    }
    static const wchar_t* const acts[5] = {L"Activity", L"Vehicle", L"Status", L"Time", L"Event"};
    for (int i = 0; i < 5; i++) {
        std::wstring t = T(acts[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (wchar_t*)t.c_str();
        ListView_SetColumn(i < 3 ? g_activityControls.table : g_activityControls.log, i < 3 ? i : i - 3, &c);
    }
}

static void SortTable(std::vector<game::Car>& cars) {
    if (g_table.sort.empty())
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
        for (auto& by : g_table.sort) {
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
        for (size_t i = 0; i < g_table.sort.size(); i++) {
            const Value &x = a.v[i], &y = b.v[i];
            const bool down = g_table.sort[i].down;
            if (g_table.sort[i].column == 7 && (x.n < 0) != (y.n < 0))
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
    r.reserve(keys.size());
    for (auto& k : keys)
        r.push_back(cars[k.at]);
    cars.swap(r);
}

bool Refresh(bool quiet) {
    if (!HasGame()) {
        ShowWaiting();
        return false;
    }
    std::set<std::wstring> keep = Checked();
    game::Snapshot s;
    if (!RunOnMain([&] { s = game::TakeSnapshot(); })) {
        Status(T(L"The game is not responding right now (loading?). Try again in a moment."));
        return false;
    }
    MarkOwn(s.cars);
    SortTable(s.cars);
    g_table.snapshot = s;
    g_poll.updatedAt = GetTickCount();
    Fill(keep);
    FillZones();
    ShowCurrent();
    if (!s.err.empty()) {
        Log("%s", s.err.c_str());
        SetLink(Link::NO_SAVE);
        Status(T(game::W(s.err)));
        return false;
    }
    SetLink(Link::READY);
    int free = 0, garage = 0;
    for (auto& c : g_table.snapshot.cars)
        if (c.lock == game::L_FREE) {
            free++;
            garage += c.garage;
        }
    if (!quiet)
        Status(T(L"{0} own vehicles, {1} of them editable ({2} in the garage).",
                 {std::to_wstring(g_table.snapshot.cars.size()), std::to_wstring(free), std::to_wstring(garage)}) +
               (s.dlc ? L"" : T(L" Sport and race parts are not available without the tuning DLC.")));
    return true;
}

void LiveUpdate(game::Snapshot& s) {
    if (!s.err.empty())
        return;
    MarkOwn(s.cars);
    std::set<std::wstring> keep = Checked();
    if (g_poll.resultAt && GetTickCount() - g_poll.resultAt > 60000) {
        g_run.results.clear();
        g_poll.resultAt = 0;
    }
    POINT p;
    RECT r;
    GetCursorPos(&p);
    GetWindowRect(g_listControls.table, &r);
    if (PtInRect(&r, p) && GetForegroundWindow() == g_window.main) {
        std::map<std::wstring, int> at;
        for (size_t i = 0; i < g_table.snapshot.cars.size(); i++)
            at[g_table.snapshot.cars[i].id] = (int)i;
        auto pos = [&](const game::Car& c) {
            auto f = at.find(c.id);
            return f == at.end() ? 1 << 30 : f->second;
        };
        std::stable_sort(s.cars.begin(), s.cars.end(),
                         [&](const game::Car& a, const game::Car& b) { return pos(a) < pos(b); });
    } else
        SortTable(s.cars);
    g_table.snapshot = s;
    Fill(keep);
    FillZones();
    ShowCurrent();
}

void SortBy(int column, bool more) {
    if (column < 0 || column >= COLUMNS)
        return;
    auto at =
        std::find_if(g_table.sort.begin(), g_table.sort.end(), [&](const SortKey& k) { return k.column == column; });
    if (!more && !(g_table.sort.size() == 1 && at != g_table.sort.end()))
        g_table.sort = {{column, false}};
    else if (at == g_table.sort.end())
        g_table.sort.push_back({column, false});
    else if (!at->down)
        at->down = true;
    else
        g_table.sort.erase(at);
    std::wstring by, down;
    for (auto& k : g_table.sort) {
        by += (by.empty() ? L"" : L"|") + std::wstring(TITLES[k.column]);
        down += k.down ? L"1" : L"0";
    }
    IniSet(L"SortBy", by);
    IniSet(L"SortDown", down.empty() ? L"0" : down);
    std::set<std::wstring> keep = Checked();
    if (g_table.sort.empty())
        game::SortCars(g_table.snapshot.cars);
    else
        SortTable(g_table.snapshot.cars);
    SetHeaders();
    Fill(keep);
}

void TickAll(bool on) {
    std::set<std::wstring> keep = g_hiddenTicks;  // the search limits this to the vehicles found
    if (on)
        for (int i : g_table.rows) {
            auto& c = g_table.snapshot.cars[i];
            if (Tickable(c) && c.lock == game::L_FREE && !c.service)
                keep.insert(c.id);
        }
    if (on && keep.size() == g_hiddenTicks.size())
        for (int i : g_table.rows)
            if (HasAd(g_table.snapshot.cars[i]))
                keep.insert(g_table.snapshot.cars[i].id);
    Fill(keep);
    if (!g_run.busy)
        Status(T(L"{0} vehicles ticked.", {std::to_wstring(Chosen().size())}));
}

void Untick(const std::vector<std::wstring>& ids) {
    std::set<std::wstring> keep = Checked();
    g_run.ticks.clear();
    for (auto& id : ids)
        if (keep.erase(id))
            g_run.ticks.insert(id);
    Fill(keep);
}

void ShowForSale(const std::wstring& id, double price) {  // right away, without reading all vehicles again
    for (auto& c : g_table.snapshot.cars)
        if (c.id == id) {
            c.lock = game::L_FOR_SALE;
            c.offer = price;
        }
}

void TickWorn() {
    wchar_t t[8] = L"";
    GetWindowTextW(g_listControls.limit, t, 8);
    int limit = *t ? std::min(std::max(_wtoi(t), 1), 100) : 100;
    SetWindowTextW(g_listControls.limit, std::to_wstring(limit).c_str());
    IniSet(L"ConditionLimit", std::to_wstring(limit));
    std::set<std::wstring> keep = g_hiddenTicks;
    size_t before = keep.size();
    for (int i : g_table.rows) {
        auto& c = g_table.snapshot.cars[i];
        if (c.lock == game::L_FREE && !c.service && c.condition < limit / 100.0 - 1e-9)
            keep.insert(c.id);
    }
    Fill(keep);
    if (!g_run.busy)
        Status(T(L"{0} vehicles with a condition below {1} % ticked.",
                 {std::to_wstring(keep.size() - before), std::to_wstring(limit)}));
}

// Ctrl+click ticks or unticks a row, Shift+click does the same for everything between the last click and this row.
static std::wstring g_anchor;

static bool g_anchorOn = true;

LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_NCDESTROY)
        g_comctl.removeSubclass(h, ListProc, id);
    if (m != WM_LBUTTONDOWN && m != WM_LBUTTONDBLCLK)
        return g_comctl.defSubclassProc(h, m, wp, lp);
    LVHITTESTINFO t{};
    t.pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
    int row = ListView_SubItemHitTest(h, &t);
    if (row < 0 || row >= (int)g_table.rows.size())
        return g_comctl.defSubclassProc(h, m, wp, lp);
    std::wstring car = g_table.snapshot.cars[g_table.rows[row]].id;
    bool ctrl = wp & MK_CONTROL, shift = wp & MK_SHIFT;
    if (!ctrl && !shift) {
        bool was = ListView_GetCheckState(h, row);
        LRESULT r = g_comctl.defSubclassProc(h, m, wp, lp);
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
        for (size_t i = 0; i < g_table.rows.size(); i++)
            if (g_table.snapshot.cars[g_table.rows[i]].id == g_anchor)
                from = (int)i;
    bool on = shift ? g_anchorOn : !ListView_GetCheckState(h, row);
    if (!Tickable(g_table.snapshot.cars[g_table.rows[row]]) && !shift) {
        Status(T(L"This vehicle is not touched: ") + StateText(g_table.snapshot.cars[g_table.rows[row]]));
        return 0;
    }
    g_table.filling = true;
    for (int i = std::min(from, row); i <= std::max(from, row); i++)
        if (Tickable(g_table.snapshot.cars[g_table.rows[i]]))
            ListView_SetCheckState(h, i, on);
    g_table.filling = false;
    ShowTicks();
    if (!shift) {
        g_anchor = car;
        g_anchorOn = on;
    }
    return 0;
}

void LockMenu(int row) {
    if (row < 0 || row >= (int)g_table.rows.size())
        return;
    game::Car car = g_table.snapshot.cars[g_table.rows[row]];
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
    if (g_saleQueue.places.count(car.id) && !g_run.ids.count(car.id))
        AppendMenuW(m, MF_STRING, 4, T(L"Remove {0} from the sale queue", {car.name}).c_str());
    SetForegroundWindow(g_window.main);
    int a = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_window.main, nullptr);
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
        for (auto& c : g_table.snapshot.cars)
            if (all.count(c.id))
                SetOwn(c.id, false);
    }  // only those of this save
    ListView_SetItemState(g_listControls.table, -1, 0, LVIS_SELECTED);
    Refresh(true);  // the selection would hide the color
    Status(a == 3 ? T(L"All vehicles are unlocked.")
           : a == 2
               ? T(L"{0} vehicles are locked. Nothing changes them until you unlock them.",
                   {std::to_wstring(ticked.size())})
               : T(own ? L"{0} is unlocked." : L"{0} is locked. Nothing changes it until you unlock it.", {car.name}));
}

void SaveColumns() {
    std::wstring s;
    for (int i = 0; i < COLUMNS; i++)
        s += (i ? L"," : L"") + std::to_wstring(ListView_GetColumnWidth(g_listControls.table, i));
    IniSet(L"ColumnWidths", s);
}
