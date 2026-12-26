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

HWND g_wnd, hList, hStatus, hBar, hParts, hLang, hZone, hTalk, hColor, hTick;

HWND hWash, hBody, hRepair, hPlates, hFuel, hKm, hOdo, hPhoto, hEndless, hSoap, hAccel, hRep, hSpeed, hJump, hCrowd,
    hTrip, hMoney, hBalance, hHold, hTablet, hDeal[game::DEALS];

HWND g_content, g_bar, hTitle, hSub, hLangLabel, hListTitle, hCount, hCancel, hScope[3], hSec[8], hScopeLabel,
    hHeadRepair, hHeadTele, hHeadPaint, hPartsLabel, hZoneLabel, hColorLabel, hColorNote, hTalkLabel, hTalkHint,
    hExtraHint, hDealName[game::DEALS], hTimesLabel[5], hTimesX[5];

std::vector<HWND> g_secCtl[8];
std::set<HWND> g_onBg, g_muted;

BOOL(WINAPI* pSetWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);

BOOL(WINAPI* pRemoveWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR);

LRESULT(WINAPI* pDefSubclassProc)(HWND, UINT, WPARAM, LPARAM);

HRESULT(WINAPI* pSetWindowTheme)(HWND, LPCWSTR, LPCWSTR);

HWND hSearch, hRange, hRangeLabel, hSaleHint, hFixed, hLeasing, hOnline, hWarranty, hSalePark, hSalePhotos, hPrice,
    hLimit, hLimitLabel, hLimitUnit, hBuying, hSelling;

HWND hBrand, hModel, hNewColor, hNewZone, hSpawnHint, hBrandLabel, hModelLabel, hNewColorLabel, hNewZoneLabel;
HWND hActs, hLog;
HWND g_hot;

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

HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec, DWORD ex, HWND parent) {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | st, 0, 0, 10, 10,
                             parent ? parent : g_content, (HMENU)(INT_PTR)id, g_self, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    if ((st & BS_TYPEMASK) == BS_OWNERDRAW && !wcscmp(cls, L"BUTTON"))
        pSetWindowSubclass(c, ButtonProc, 2, 0);
    if (sec >= 0)
        g_secCtl[sec].push_back(c);
    return c;
}

std::vector<std::pair<HWND, std::wstring>> g_texts;

HWND TCtl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec) {
    HWND c = Ctl(cls, L"", st, id, sec);
    g_texts.push_back({c, text});
    return c;
}

bool IsOn(HWND h) {
    return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

HWND hFilter, hSellSite, hSellOnline, hHaggle, hHaggleLabel, hSellMin, hSellMinLabel, hSellMinUnit, hSellHint, hShow,
    hShowBy, hShowModel, hShowColor, hShowLabel[3], hTrucks, hSafes, hPicks, hUnlock;

HWND hItems, hCell, hItemHint, hItemSearch, hItemCount, hNewKind, hNewItem, hNewNum, hNewCond, hItemText[4];

int Field(HWND h, int empty, int least, int most) {
    wchar_t t[8] = L"";
    GetWindowTextW(h, t, 8);
    return *t ? std::min(std::max(_wtoi(t), least), most) : empty;
}

HWND hLegend;
HWND hSpaces;

HWND Head(const wchar_t* text, int sec) {
    HWND h = TCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, sec);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_fontBold, TRUE);
    return h;
}

HWND Muted(const wchar_t* text, int sec, DWORD st) {
    HWND h = TCtl(L"STATIC", text, st | SS_NOPREFIX, 0, sec);
    g_muted.insert(h);
    return h;
}

HWND Pill(const wchar_t* text, int id, int sec) {
    return TCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id, sec);
}
