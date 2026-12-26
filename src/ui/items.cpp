#include "ui/items.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/app.h"
#include "core/settings.h"
#include "game/types.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/format.h"
#include "ui/status.h"
#include "ui/theme.h"

// The cell that is being edited
struct CellEdit {
    int column = 0;
    int row = 0;
    std::vector<game::Item> items;
};

static CellEdit g_cellEdit;
ItemTable g_items;

static std::vector<int> g_itemRows;
static const wchar_t* const ITEM_TITLES[ITEM_COLUMNS] = {L"Item", L"Kind", L"Condition", L"Number", L"Price", L""};

int Where() {
    return g_items.where;
}

static std::wstring ItemKey(const game::Item& i) {
    return i.name + L"|" + game::W(i.id.c_str()) + L"|" + std::to_wstring(i.percent);
}

void ItemHeaders() {
    for (int i = 0; i < ITEM_COLUMNS; i++) {
        std::wstring t = (i == g_items.sort ? g_items.sortDown ? L"\u2193 " : L"\u2191 " : L"") +
                         (*ITEM_TITLES[i] ? T(ITEM_TITLES[i]) : L"");
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (wchar_t*)t.c_str();
        ListView_SetColumn(g_itemControls.table, i, &c);
    }
}

void FillItems() {  // rows are reused and the selection is kept
    if (g_itemControls.cell)
        return;  // not while a cell is being edited
    std::set<std::wstring> chosen;
    for (int i = -1; (i = ListView_GetNextItem(g_itemControls.table, i, LVNI_SELECTED)) >= 0;) {
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = i;
        ListView_GetItem(g_itemControls.table, &it);
        if (it.lParam)
            chosen.insert((const wchar_t*)it.lParam);
    }
    static std::vector<std::wstring> keys;  // the rows point to these
    wchar_t t[64] = L"";
    GetWindowTextW(g_itemControls.search, t, 64);
    std::wstring find = Lower(t);
    g_itemRows.clear();
    for (size_t i = 0; i < g_items.list.rows.size(); i++) {
        auto& r = g_items.list.rows[i];
        if (find.empty() || Lower(r.name + L"\n" + T(KIND_NAMES[r.kind])).find(find) != find.npos)
            g_itemRows.push_back((int)i);
    }
    std::stable_sort(g_itemRows.begin(), g_itemRows.end(), [](int x, int y) {
        auto &a = g_items.list.rows[x], &b = g_items.list.rows[y];
        auto text = [](const std::wstring& p, const std::wstring& q) {
            return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, p.c_str(), -1, q.c_str(),
                                  -1) -
                   CSTR_EQUAL;
        };
        double d = g_items.sort == 1   ? text(T(KIND_NAMES[a.kind]), T(KIND_NAMES[b.kind]))
                   : g_items.sort == 2 ? a.percent - b.percent
                   : g_items.sort == 3 ? a.count - b.count
                   : g_items.sort == 4 ? a.price - b.price
                                       : 0;
        if (d == 0)
            d = text(a.name, b.name);
        if (d == 0 && a.percent != b.percent)
            return a.percent > b.percent;
        return g_items.sortDown ? d > 0 : d < 0;
    });
    std::map<std::wstring, std::set<std::string>> same;
    for (auto& r : g_items.list.rows)
        same[r.name].insert(r.id);  // some variants of a part have the same name
    std::vector<std::wstring> now;
    now.reserve(g_itemRows.size());
    for (int i : g_itemRows)
        now.push_back(ItemKey(g_items.list.rows[i]));
    keys.swap(now);
    SendMessageW(g_itemControls.table, WM_SETREDRAW, FALSE, 0);
    int have = ListView_GetItemCount(g_itemControls.table), n = (int)g_itemRows.size();
    while (have > n)
        ListView_DeleteItem(g_itemControls.table, --have);
    for (int i = 0; i < n; i++) {
        auto& r = g_items.list.rows[g_itemRows[i]];
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = i;
        it.lParam = (LPARAM)keys[i].c_str();
        if (i >= have)
            ListView_InsertItem(g_itemControls.table, &it);
        else
            ListView_SetItem(g_itemControls.table, &it);
        std::wstring c[5] = {
            r.name + (same[r.name].size() > 1 && !r.id.empty() ? L" (" + game::W(r.id.c_str()) + L")" : L""),
            T(KIND_NAMES[r.kind]), std::to_wstring(r.percent) + L" %", std::to_wstring(r.count), Num(r.price)};
        for (int k = 0; k < COL_DELETE; k++) {
            wchar_t old[256] = L"";
            ListView_GetItemText(g_itemControls.table, i, k, old, 256);
            if (c[k] != old)
                ListView_SetItemText(g_itemControls.table, i, k, (wchar_t*)c[k].c_str());
        }
        ListView_SetItemState(g_itemControls.table, i, chosen.count(keys[i]) ? LVIS_SELECTED : 0, LVIS_SELECTED);
    }
    SendMessageW(g_itemControls.table, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_itemControls.table, nullptr, FALSE);
    int all = 0;
    for (auto& r : g_items.list.rows)
        all += r.count;
    SetWindowTextW(g_itemControls.count, g_items.list.ok ? T(L"{0} items, {1} of {2} slots used",
                                                             {std::to_wstring(all), std::to_wstring(g_items.list.used),
                                                              std::to_wstring(g_items.list.capacity)})
                                                               .c_str()
                                                         : T(L"No save loaded").c_str());
}

void FillNewItems() {  // the items of the chosen kind
    int kind = (int)SendMessageW(g_itemControls.newKind, CB_GETCURSEL, 0, 0),
        old = (int)SendMessageW(g_itemControls.newItem, CB_GETCURSEL, 0, 0), select = 0;
    LPARAM before = old >= 0 ? SendMessageW(g_itemControls.newItem, CB_GETITEMDATA, old, 0) : -1;
    SendMessageW(g_itemControls.newItem, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_itemControls.newItem, CB_RESETCONTENT, 0, 0);
    std::vector<int> in;
    for (size_t i = 0; i < g_items.catalog.size(); i++)
        if (g_items.catalog[i].kind == kind)
            in.push_back((int)i);
    std::sort(in.begin(), in.end(), [](int a, int b) {
        return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS,
                              g_items.catalog[a].name.c_str(), -1, g_items.catalog[b].name.c_str(),
                              -1) == CSTR_LESS_THAN;
    });
    for (int i : in) {
        int at = (int)SendMessageW(g_itemControls.newItem, CB_ADDSTRING, 0, (LPARAM)g_items.catalog[i].name.c_str());
        SendMessageW(g_itemControls.newItem, CB_SETITEMDATA, at, i);
        if (i == before)
            select = at;
    }
    SendMessageW(g_itemControls.newItem, CB_SETCURSEL, select, 0);
    SendMessageW(g_itemControls.newItem, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_itemControls.newItem, nullptr, TRUE);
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
        g_items.list = std::move(l);
        FillItems();
    }
    g_items.readAt = GetTickCount();
}

std::vector<game::Item> ChosenItems() {
    std::vector<game::Item> r;
    for (int i = -1;
         (i = ListView_GetNextItem(g_itemControls.table, i, LVNI_SELECTED)) >= 0 && i < (int)g_itemRows.size();)
        r.push_back(g_items.list.rows[g_itemRows[i]]);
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

void DeleteItems(const std::vector<game::Item>& rows) {
    int all = 0;
    for (auto& r : rows)
        all += r.count;
    if (!all)
        return;
    if (all > 1) {
        std::wstring q = rows.size() == 1 ? T(L"Delete {0} x {1}?", {std::to_wstring(all), rows[0].name})
                                          : T(L"Delete {0} items from {1} rows?",
                                              {std::to_wstring(all), std::to_wstring(rows.size())});
        int a = MessageBoxW(g_window.main, (q + L"\n" + T(L"This cannot be undone without loading a save.")).c_str(),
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

void CloseCell(bool take) {
    if (!g_itemControls.cell)
        return;
    HWND h = g_itemControls.cell;
    wchar_t t[8] = L"";
    GetWindowTextW(h, t, 8);
    g_itemControls.cell = nullptr;
    DestroyWindow(h);
    ListView_RedrawItems(g_itemControls.table, g_cellEdit.row, g_cellEdit.row);
    if (!take || !*t)
        return;
    if (g_cellEdit.column == COL_CONDITION)
        SetItemCondition(g_cellEdit.items, std::min(_wtoi(t), 100));
    else
        SetItemNumber(g_cellEdit.items, _wtoi(t));
}

static LRESULT CALLBACK CellProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_NCDESTROY)
        g_comctl.removeSubclass(h, CellProc, id);
    if (m == WM_GETDLGCODE)
        return DLGC_WANTALLKEYS | g_comctl.defSubclassProc(h, m, wp, lp);
    if (m == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) {
        HWND list = g_itemControls.table;
        PostMessageW(list, WM_APP + 1, wp != VK_ESCAPE, 0);
        return 0;
    }
    if (m == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB))
        return 0;
    if (m == WM_KILLFOCUS && h == g_itemControls.cell)
        PostMessageW(g_itemControls.table, WM_APP + 1, 1, 0);
    return g_comctl.defSubclassProc(h, m, wp, lp);
}

static RECT CellRect(int row, int column) {
    RECT r{};
    if (column)
        ListView_GetSubItemRect(g_itemControls.table, row, column, LVIR_BOUNDS, &r);
    else
        ListView_GetItemRect(g_itemControls.table, row, &r, LVIR_LABEL);
    InflateRect(&r, -S(column == COL_DELETE ? 6 : 8), -S(2));
    return r;
}

static void OpenCell(int row, int column) {
    g_cellEdit.items = ChosenItems();
    if (g_cellEdit.items.empty() || row >= (int)g_itemRows.size())
        return;
    auto& r = g_items.list.rows[g_itemRows[row]];
    RECT c = CellRect(row, column);
    g_cellEdit.column = column;
    g_cellEdit.row = row;
    int middle = (c.top + c.bottom) / 2;
    InflateRect(&c, -S(4), 0);
    c.top = middle - S(9);
    c.bottom = middle + S(9);
    HWND h =
        CreateWindowExW(0, L"EDIT", std::to_wstring(column == COL_CONDITION ? r.percent : r.count).c_str(),
                        WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL, c.left, c.top, c.right - c.left,
                        c.bottom - c.top, g_itemControls.table, nullptr, g_app.instance, nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_theme.font, FALSE);
    SendMessageW(h, EM_SETLIMITTEXT, column == COL_CONDITION ? 3 : 4, 0);
    g_comctl.setSubclass(h, CellProc, 4, 0);
    g_itemControls.cell = h;
    SetFocus(h);
    SendMessageW(h, EM_SETSEL, 0, -1);
    ListView_RedrawItems(g_itemControls.table, row, row);
}

LRESULT CALLBACK ItemsProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_NCDESTROY)
        g_comctl.removeSubclass(h, ItemsProc, id);
    if (m == WM_APP + 1) {
        CloseCell(wp != 0);
        return 0;
    }
    if (g_itemControls.cell && (m == WM_VSCROLL || m == WM_HSCROLL || m == WM_MOUSEWHEEL))
        CloseCell(true);
    if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) {
        if (g_itemControls.cell)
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
    return g_comctl.defSubclassProc(h, m, wp, lp);
}

LRESULT DrawItemCell(NMLVCUSTOMDRAW* d) {
    int row = (int)d->nmcd.dwItemSpec, col = d->iSubItem;
    HDC dc = d->nmcd.hdc;
    if (row >= (int)g_itemRows.size())
        return CDRF_DODEFAULT;
    RECT all;
    ListView_GetSubItemRect(g_itemControls.table, row, col, LVIR_BOUNDS, &all);
    RECT c = CellRect(row, col);
    bool chosen = ListView_GetItemState(g_itemControls.table, row, LVIS_SELECTED);
    HBRUSH back = CreateSolidBrush(chosen ? C_DOWN : row % 2 ? C_ROW : C_CARD);
    FillRect(dc, &all, back);
    DeleteObject(back);
    HPEN pen = CreatePen(PS_SOLID, 1,
                         g_itemControls.cell && row == g_cellEdit.row && col == g_cellEdit.column ? C_ACCENT
                                                                                                  : RGB(200, 205, 212));
    HBRUSH br = CreateSolidBrush(C_CARD);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
    RoundRect(dc, c.left, c.top, c.right, c.bottom, S(6), S(6));
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
    DeleteObject(br);
    auto& r = g_items.list.rows[g_itemRows[row]];
    std::wstring t = col == COL_DELETE      ? T(L"Delete")
                     : col == COL_CONDITION ? std::to_wstring(r.percent) + L" %"
                                            : std::to_wstring(r.count);
    HGDIOBJ of = SelectObject(dc, g_theme.font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, col == COL_DELETE ? RGB(180, 40, 40) : C_TEXT);
    DrawTextW(dc, t.c_str(), -1, &c, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, of);
    return CDRF_SKIPDEFAULT;
}

void ItemWidths(int w) {  // the name gets the remaining width
    const int fixed[ITEM_COLUMNS] = {0, 170, 110, 110, 100, 110};
    int rest = w - GetSystemMetrics(SM_CXVSCROLL) - S(4);
    for (int i = 1; i < ITEM_COLUMNS; i++) {
        rest -= S(fixed[i]);
        if (ListView_GetColumnWidth(g_itemControls.table, i) != S(fixed[i]))
            ListView_SetColumnWidth(g_itemControls.table, i, S(fixed[i]));
    }
    if (ListView_GetColumnWidth(g_itemControls.table, 0) != std::max(rest, S(160)))
        ListView_SetColumnWidth(g_itemControls.table, 0, std::max(rest, S(160)));
}

void ChooseWhere(int k) {
    CloseCell(false);
    g_items.where = k;
    IniSet(L"ItemsIn", std::to_wstring(k));
    ListView_SetItemState(g_itemControls.table, -1, 0, LVIS_SELECTED);
    ReadItems();
    for (int i = 0; i < 2; i++)
        InvalidateRect(GetDlgItem(g_window.content, ID_WHERE + i), nullptr, FALSE);
}

void AddItem() {
    int at = (int)SendMessageW(g_itemControls.newItem, CB_GETCURSEL, 0, 0),
        i = at < 0 ? -1 : (int)SendMessageW(g_itemControls.newItem, CB_GETITEMDATA, at, 0),
        number = Field(g_itemControls.newNumber, 1, 1, 999), percent = Field(g_itemControls.newCondition, 100, 0, 100),
        done = 0;
    if (i < 0 || i >= (int)g_items.catalog.size())
        return;
    std::string err;
    AddInParts(g_items.catalog[i].id, number, percent, done, err);
    ItemsChanged(done ? T(L"{0} x {1} added.", {std::to_wstring(done), g_items.catalog[i].name}) : L"", 0, err);
}
