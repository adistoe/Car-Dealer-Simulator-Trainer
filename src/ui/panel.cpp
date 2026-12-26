#include "ui/panel.h"

#include <windows.h>

#include <algorithm>

#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/layout.h"
#include "ui/theme.h"
#include "win/gdi.h"

LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
    case WM_NOTIFY:
    case WM_DRAWITEM:
        return SendMessageW(g_window.main, m, wp, lp);
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HWND c = (HWND)lp;
        bool bg = g_controlGroups.onBackground.count(c) > 0;
        SetBkColor((HDC)wp, bg ? C_BG : C_CARD);
        SetTextColor((HDC)wp, g_controlGroups.muted.count(c) ? C_MUTED : C_TEXT);
        return (LRESULT)(bg ? g_theme.background : g_theme.card);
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
        {
            win::MemoryDc mem(CreateCompatibleDC(dc));
            win::Bitmap bmp(CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom)));
            win::Selected bitmap(mem.get(), bmp.get());
            PaintPanel(h, mem.get());
            BitBlt(dc, 0, 0, r.right, r.bottom, mem.get(), 0, 0, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);
        int p = g_layout.scroll;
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
        if (h == g_window.content) {
            Scroll(g_layout.scroll - GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA);
            return 0;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}
