#include "ui/drawing.h"

#include <windows.h>

#include <algorithm>
#include <string>

#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/items.h"
#include "ui/layout.h"
#include "ui/sections.h"
#include "ui/theme.h"

void PaintPanel(HWND h, HDC dc) {
    RECT r;
    GetClientRect(h, &r);
    FillRect(dc, &r, h == g_window.bar ? g_theme.card : g_theme.background);
    HPEN line = CreatePen(PS_SOLID, 1, C_LINE);
    HGDIOBJ op = SelectObject(dc, line);
    if (h == g_window.bar) {
        MoveToEx(dc, 0, 0, nullptr);
        LineTo(dc, r.right, 0);
    } else {
        HGDIOBJ ob = SelectObject(dc, g_theme.card);
        for (auto& c : g_layout.cards) {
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

void DrawButton(DRAWITEMSTRUCT* d) {
    int id = (int)d->CtlID;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    bool down = d->itemState & ODS_SELECTED, off = d->itemState & ODS_DISABLED,
         hot = !off && g_window.hot == d->hwndItem;
    FillRect(dc, &r, g_controlGroups.onBackground.count(d->hwndItem) ? g_theme.background : g_theme.card);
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
            if (g_layout.open[k]) {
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
        SelectObject(dc, g_theme.fontSection);
        SetTextColor(dc, C_TEXT);
        a.left = r.left + S(44);
        std::wstring t = T(SECTIONS[k]);
        DrawTextW(dc, t.c_str(), -1, &a, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SIZE sz;
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
        SelectObject(dc, g_theme.font);
        SetTextColor(dc, C_MUTED);
        a.left += sz.cx + S(24);
        a.right -= S(20);
        std::wstring s = SectionSummary(k);
        DrawTextW(dc, s.c_str(), -1, &a, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    } else {  // rounded buttons: blue for the main actions and the chosen vehicles, white for the rest
        bool scope = id >= ID_SCOPE && id < ID_SCOPE + 3,
             on = scope ? g_layout.scope == id - ID_SCOPE
                        : id == ID_WHERE + g_items.where || id == ID_SEL || id == ID_TELEPORT || id == ID_PAINT ||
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
        SelectObject(dc, on ? g_theme.fontBold : g_theme.font);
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

void Redraw(HWND h) {
    if (h)
        InvalidateRect(h, nullptr, FALSE);
}

void RedrawHeads() {
    for (HWND h : g_window.sections)
        Redraw(h);
    for (HWND h : g_editControls.scope)
        Redraw(h);
}

LRESULT CALLBACK HeaderProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_COMMAND && (HWND)lp == g_listControls.tickAll) {
        if (HIWORD(wp) == BN_CLICKED)
            SendMessageW(g_window.main, WM_COMMAND, wp, lp);
        return 0;
    }
    if (m == WM_SIZE)
        SetWindowPos(g_listControls.tickAll, nullptr, S(6), std::max(0, (HIWORD(lp) - S(13)) / 2), S(13), S(13),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    if (m == WM_NCDESTROY)
        g_comctl.removeSubclass(h, HeaderProc, id);
    return g_comctl.defSubclassProc(h, m, wp, lp);
}
