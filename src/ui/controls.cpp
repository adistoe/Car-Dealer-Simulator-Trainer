#include "ui/controls.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cwchar>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/app.h"
#include "ui/theme.h"

CommonControls g_comctl;
ControlGroups g_controlGroups;
ActivityControls g_activityControls;
ItemControls g_itemControls;
SpawnControls g_spawnControls;
ShowroomControls g_showroomControls;
AdControls g_adControls;
ExtraControls g_extraControls;
DealControls g_dealControls;
TradeControls g_tradeControls;
EditControls g_editControls;
ListControls g_listControls;
WindowControls g_window;

static LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_MOUSEMOVE && g_window.hot != h) {
        g_window.hot = h;
        InvalidateRect(h, nullptr, FALSE);
        TRACKMOUSEEVENT t{};
        t.cbSize = sizeof(t);
        t.dwFlags = TME_LEAVE;
        t.hwndTrack = h;
        TrackMouseEvent(&t);
    }
    if (m == WM_MOUSELEAVE) {
        if (g_window.hot == h)
            g_window.hot = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_LBUTTONDBLCLK)
        m = WM_LBUTTONDOWN;  // fast clicks on + and - all count
    if (m == WM_NCDESTROY)
        g_comctl.removeSubclass(h, ButtonProc, id);
    return g_comctl.defSubclassProc(h, m, wp, lp);
}

HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec, DWORD ex, HWND parent) {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | st, 0, 0, 10, 10,
                             parent ? parent : g_window.content, (HMENU)(INT_PTR)id, g_app.instance, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_theme.font, TRUE);
    if ((st & BS_TYPEMASK) == BS_OWNERDRAW && !wcscmp(cls, L"BUTTON"))
        g_comctl.setSubclass(c, ButtonProc, 2, 0);
    if (sec >= 0)
        g_controlGroups.sections[sec].push_back(c);
    return c;
}

HWND TCtl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec) {
    HWND c = Ctl(cls, L"", st, id, sec);
    g_controlGroups.translated.push_back({c, text});
    return c;
}

bool IsOn(HWND h) {
    return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

int Field(HWND h, int empty, int least, int most) {
    wchar_t t[8] = L"";
    GetWindowTextW(h, t, 8);
    return *t ? std::min(std::max(_wtoi(t), least), most) : empty;
}

HWND Head(const wchar_t* text, int sec) {
    HWND h = TCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, sec);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_theme.fontBold, TRUE);
    return h;
}

HWND Muted(const wchar_t* text, int sec, DWORD st) {
    HWND h = TCtl(L"STATIC", text, st | SS_NOPREFIX, 0, sec);
    g_controlGroups.muted.insert(h);
    return h;
}

HWND Pill(const wchar_t* text, int id, int sec) {
    return TCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id, sec);
}
