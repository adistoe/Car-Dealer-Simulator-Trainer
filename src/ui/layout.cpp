#include "ui/layout.h"

#include <windows.h>

#include <algorithm>
#include <vector>

#include "core/job_state.h"
#include "game/contracts.h"
#include "game/sale_ads.h"
#include "ui/activity.h"
#include "ui/controls.h"
#include "ui/items.h"
#include "ui/table_info.h"
#include "ui/theme.h"

LayoutState g_layout;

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

// Returns the height of everything for this width; places the controls only if apply is set.
static int Arrange(int cw, int tableH, bool apply) {
    HDWP keep = g_dwp;
    if (!apply)
        g_dwp = nullptr;
    std::vector<Card> cards;
    const int M = S(16), P = S(20), x0 = M + P, iw = std::max(cw - 2 * x0, S(600)), top = apply ? -g_layout.scroll : 0;
    int y = top;
    // Title bar
    Put(g_window.title, M + S(2), y + S(12), S(340), S(32));
    Put(g_window.version, M + S(3), y + S(44), S(240), S(18));
    int bx = cw - M;
    bx -= S(116);
    Put(GetDlgItem(g_window.content, ID_RELOAD), bx, y + S(20), S(116), S(34));
    bx -= S(124);
    Put(GetDlgItem(g_window.content, ID_DIAG), bx, y + S(20), S(116), S(34));
    bx -= S(154);
    Put(GetDlgItem(g_window.content, ID_RESET), bx, y + S(20), S(146), S(34));
    bx -= S(180);
    Put(g_window.language, bx, y + S(24), S(172), S(300));
    {
        int lw = cw < S(1010) ? 0 : S(90);
        bx -= lw + S(6);
        Put(g_window.languageLabel, bx, y + S(28), lw, S(20));
    }  // no room for the label in a narrow window
    y += S(74);
    // Vehicle table
    {
        bool wide = iw >= S(1180);
        int th = wide ? S(50) : S(88);
        HDC dc = GetDC(g_window.content);
        int lh = Legend(dc, iw, false), sh = Spaces(dc, iw, false);
        ReleaseDC(g_window.content, dc);
        const int head = th, spaces = sh + S(18);
        th += spaces;
        Card c{{M, y, cw - M, y + th + tableH}, head, {}};
        Put(g_listControls.title, x0, y + S(14), S(130), S(24));
        {
            int sw = std::min(S(260), iw / 3);
            Put(g_listControls.count, x0 + S(134), y + S(17), iw - S(134) - sw - S(60) - (wide ? S(326) + S(208) : 0),
                S(20));
            int lx = wide ? cw - x0 - sw - S(38) - S(518) : x0, ly = wide ? y : y + S(38);
            Put(GetDlgItem(g_window.content, ID_WORN), lx, ly + S(10), S(176), S(30));
            Put(g_listControls.limitLabel, lx + S(184), ly + S(17), S(42), S(20));
            Put(g_listControls.limit, lx + S(228), ly + S(13), S(40), S(24));
            Put(g_listControls.limitUnit, lx + S(272), ly + S(17), S(16), S(20));
            Put(g_listControls.filter, wide ? cw - x0 - sw - S(38) - S(208) : cw - x0 - S(200), ly + S(13), S(200),
                S(300));
            Put(g_listControls.search, cw - x0 - sw - S(38), y + S(13), sw, S(24));
            Put(GetDlgItem(g_window.content, ID_CLEAR), cw - x0 - S(32), y + S(10), S(32), S(30));
        }
        Put(g_listControls.spaces, x0, y + head + S(9), iw, sh);
        if (apply)
            g_spacesH = sh;
        Put(g_listControls.table, M + 1, y + th, cw - 2 * M - 2, std::max(tableH - lh - S(18), S(40)));
        Put(g_listControls.legend, x0, y + th + tableH - lh - S(8), iw, lh);
        cards.push_back(c);
        y += th + tableH + S(14);
    }
    // Sections
    auto section = [&](int k, auto&& body) {
        const int head = S(48);
        Card c{{M, y, cw - M, y + head}, head, {}};
        Put(g_window.sections[k], M + 1, y + 1, cw - 2 * M - 2, head - 2);
        if (g_layout.open[k]) {
            int h = body(y + head, c);
            c.r.bottom += h;
        } else
            for (HWND h : g_controlGroups.sections[k])
                Hide(h);
        cards.push_back(c);
        y = c.r.bottom + S(12);
    };
    section(7, [&](int b, Card&) {
        bool wide = iw >= S(1180);
        int ry = b + S(14), w = wide ? iw * 62 / 100 : iw, h = S(190), log = wide ? iw - w - S(16) : iw;
        Put(g_activityControls.table, x0, ry, w, h);
        int by = ry + h + S(12), x = x0;
        for (int k : {(int)ID_QDROP, (int)ID_QFIRST, (int)ID_QPAUSE}) {
            int bw = S(k == ID_QDROP ? 220 : 160);
            Put(GetDlgItem(g_window.content, k), x, by, bw, S(34));
            x += bw + S(8);
        }
        if (wide)
            Put(g_activityControls.log, x0 + w + S(16), ry, log, h);
        else {
            Put(g_activityControls.log, x0, by + S(46), iw, S(130));
            by += S(142);
        }
        if (apply)
            ActWidths(w, log);
        return by + S(34) + S(18) - b;
    });
    section(0, [&](int b, Card& c) {
        int ry = b + S(16);
        Put(g_editControls.scopeLabel, x0, ry + S(8), S(120), S(20));
        int w0 = S(170), w1 = S(150), w2 = std::max(S(230), std::min(S(400), iw - S(124) - w0 - w1 - S(16))),
            sx = x0 + S(124);
        Put(g_editControls.scope[0], sx, ry, w0, S(36));
        Put(g_editControls.scope[1], sx + w0 + S(8), ry, w1, S(36));
        Put(g_editControls.scope[2], sx + w0 + w1 + S(16), ry, w2, S(36));
        int t = ry + S(58), gap = S(32), A = std::max(S(410), iw * 46 / 100), B = (iw - A - 2 * gap) / 2;
        int xa = x0, xb = x0 + A + gap, xc = xb + B + gap, half = A / 2;
        c.lines = {xb - gap / 2, xc - gap / 2};
        Put(g_editControls.repairTitle, xa, t, A, S(22));
        Put(g_editControls.teleportTitle, xb, t, B, S(22));
        Put(g_editControls.paintTitle, xc, t, B, S(22));
        int cy = t + S(32);
        HWND boxes[6] = {g_editControls.wash, g_editControls.repair, g_editControls.body,
                         g_editControls.fuel, g_editControls.plates, g_editControls.mileage};
        for (int i = 0; i < 6; i++)
            Put(boxes[i], xa + (i % 2) * half, cy + (i / 2) * S(28), half - S(8), S(24));
        int py = cy + 3 * S(28) + S(8);
        Put(g_editControls.partsLabel, xa, py + S(5), S(56), S(20));
        Put(g_editControls.parts, xa + S(58), py, half - S(70), S(300));
        Put(g_editControls.photos, xa + half, py + S(2), half - S(8), S(24));
        int by = py + S(46);
        Put(GetDlgItem(g_window.content, ID_SEL), xa, by, std::min(S(210), A), S(38));
        Put(g_editControls.zoneLabel, xb, cy, B, S(20));
        Put(g_editControls.zone, xb, cy + S(24), B, S(420));
        Put(GetDlgItem(g_window.content, ID_TELEPORT), xb, by, std::min(S(210), B), S(38));
        Put(g_editControls.colorLabel, xc, cy, B, S(20));
        Put(g_editControls.color, xc, cy + S(24), B, S(560));
        Put(g_editControls.colorNote, xc, cy + S(62), B, S(52));
        Put(GetDlgItem(g_window.content, ID_PAINT), xc, by, std::min(S(210), B), S(38));
        return by + S(38) + S(22) - b;
    });
    section(4, [&](int b, Card&) {
        int ry = b + S(14);
        Put(g_adControls.hint, x0, ry, iw, S(20));
        ry += S(32);
        Put(g_adControls.rangeLabel, x0, ry + S(8), S(76), S(20));
        Put(g_adControls.range, x0 + S(80), ry + S(4), S(300), S(300));
        if (SendMessageW(g_adControls.range, CB_GETCURSEL, 0, 0) == game::PRICE_OWN)
            Put(g_adControls.price, x0 + S(388), ry + S(4), S(110), S(24));
        else
            Hide(g_adControls.price);
        int bw = S(182), sx = x0 + S(514);
        if (sx + 4 * (bw + S(8)) > x0 + iw + S(8)) {
            ry += S(42);
            sx = x0;
            bw = std::min(bw, (iw - S(24)) / 4);
        }
        for (int k : {(int)ID_SALE, (int)ID_EDITAD, (int)ID_OFFSALE, (int)ID_LOADAD}) {
            Put(GetDlgItem(g_window.content, k), sx, ry - S(2), bw, S(36));
            sx += bw + S(8);
        }
        ry += S(46);
        HWND opt[6] = {g_adControls.fixed,    g_adControls.leasing, g_adControls.online,
                       g_adControls.warranty, g_adControls.park,    g_adControls.photos};
        int n = std::max(1, std::min(4, iw / S(330))), colW = iw / n;
        for (int i = 0; i < 6; i++)
            Put(opt[i], x0 + (i % n) * colW, ry + (i / n) * S(28), colW - S(12), S(24));
        ry += (6 + n - 1) / n * S(28) + S(14);
        Put(g_showroomControls.keepFull, x0, ry + S(2), S(300), S(24));
        int x = x0 + S(312);
        if (iw < S(1240)) {
            ry += S(34);
            x = x0;
        }
        const int label[3] = {S(82), S(60), S(50)}, box[3] = {S(200), S(210), S(150)};
        HWND b3[3] = {g_showroomControls.order, g_showroomControls.model, g_showroomControls.color};
        for (int i = 0; i < 3; i++) {
            if (x + label[i] + box[i] > x0 + iw) {
                ry += S(34);
                x = x0;
            }
            Put(g_showroomControls.labels[i], x, ry + S(4), label[i], S(20));
            Put(b3[i], x + label[i], ry, box[i], S(420));
            x += label[i] + box[i] + S(16);
        }
        return ry + S(30) + S(14) - b;
    });
    section(5, [&](int b, Card&) {
        int ry = b + S(14), gap = S(16), n = iw >= S(1000) ? 4 : 2, w = (iw - (n - 1) * gap) / n;
        Put(g_spawnControls.hint, x0, ry, iw, S(20));
        ry += S(30);
        HWND label[4] = {g_spawnControls.brandLabel, g_spawnControls.modelLabel, g_spawnControls.colorLabel,
                         g_spawnControls.zoneLabel},
             box[4] = {g_spawnControls.brand, g_spawnControls.model, g_spawnControls.color, g_spawnControls.zone};
        for (int i = 0; i < 4; i++) {
            int x = x0 + (i % n) * (w + gap), yy = ry + (i / n) * S(60);
            Put(label[i], x, yy, w, S(20));
            Put(box[i], x, yy + S(22), w, S(i == 2 ? 560 : 420));
        }
        ry += 4 / n * S(60) + S(6);
        Put(GetDlgItem(g_window.content, ID_SPAWN), x0, ry, S(210), S(38));
        return ry + S(38) + S(18) - b;
    });
    section(1, [&](int b, Card&) {
        int ry = b + S(18);
        Put(g_tradeControls.talkLabel, x0, ry + S(5), S(130), S(20));
        Put(g_tradeControls.talk, x0 + S(134), ry, S(280), S(300));
        Put(g_tradeControls.buying, x0 + S(434), ry + S(2), S(110), S(24));
        Put(g_tradeControls.selling, x0 + S(548), ry + S(2), S(120), S(24));
        if (iw > S(960))
            Put(g_tradeControls.talkHint, x0 + S(684), ry + S(5), iw - S(684), S(20));
        else
            Hide(g_tradeControls.talkHint);
        ry += S(46);
        int n = iw >= S(1180) ? 4 : 2, colW = n == 4 ? S(290) : iw / 2;
        HWND au[2] = {g_tradeControls.sellSite, g_tradeControls.sellOnline};
        for (int i = 0; i < 4; i++) {
            int x = x0 + (i % n) * colW, yy = ry + (i / n) * S(32);
            if (i < 2) {
                Put(au[i], x, yy, colW - S(10), S(24));
                continue;
            }
            if (i == 2) {
                Put(g_tradeControls.haggleLabel, x, yy + S(3), S(80), S(20));
                Put(g_tradeControls.haggle, x + S(82), yy, S(190), S(200));
                continue;
            }
            Put(g_tradeControls.minimumLabel, x, yy + S(3), S(76), S(20));
            Put(g_tradeControls.minimum, x + S(80), yy, S(44), S(24));
            Put(g_tradeControls.minimumUnit, x + S(130), yy + S(3), colW - S(140), S(20));
        }
        ry += (n == 4 ? 1 : 2) * S(32);
        Put(g_tradeControls.sellHint, x0, ry, iw, S(20));
        ry += S(36);
        Put(g_tradeControls.balance, x0, ry + S(7), S(250), S(20));
        Put(g_tradeControls.money, x0 + S(254), ry + S(2), S(160), S(28));
        Put(GetDlgItem(g_window.content, ID_SETMONEY), x0 + S(426), ry, S(190), S(34));
        return ry + S(34) + S(20) - b;
    });
    section(2, [&](int b, Card&) {
        int n = std::max(1, std::min(3, iw / S(490))), colW = iw / n, ry = b + S(16);
        for (int k = 0; k <= game::DEALS; k++) {
            int x = x0 + (k % n) * colW, yy = ry + (k / n) * S(42);
            if (k == game::DEALS) {
                Put(g_dealControls.hold, x, yy + S(6), colW - S(10), S(24));
                break;
            }
            Put(g_dealControls.names[k], x, yy + S(8), S(150), S(20));
            Put(g_dealControls.times[k], x + S(152), yy + S(8), S(124), S(20));
            for (int j = 0; j < 3; j++)
                Put(GetDlgItem(g_window.content, ID_DEAL + 3 * k + j), x + S(280) + j * S(70), yy, S(64), S(34));
        }
        return S(16) + (game::DEALS + n) / n * S(42) + S(10);
    });
    section(3, [&](int b, Card&) {
        int ry = b + S(14);
        Put(g_extraControls.hint, x0, ry, iw, S(20));
        ry += S(30);
        HWND ex[9] = {g_extraControls.tablet,     g_extraControls.trucks,    g_extraControls.endlessFuel,
                      g_extraControls.strongWash, g_extraControls.fullSpeed, g_extraControls.odometer,
                      g_extraControls.safes,      g_extraControls.lockpicks, g_extraControls.unlock};
        int n = std::max(1, std::min(4, iw / S(360))), colW = iw / n;
        for (int i = 0; i < 9; i++)
            Put(ex[i], x0 + (i % n) * colW, ry + (i / n) * S(30), colW - S(12), S(24));
        ry += (9 + n - 1) / n * S(30) + S(10);
        int m = std::max(1, iw >= S(1550) ? 5 : std::min(3, iw / S(310))), w3 = iw / m;
        for (int i = 0; i < 5; i++) {
            int x = x0 + (i % m) * w3, yy = ry + (i / m) * S(42);
            Put(g_extraControls.timesLabels[i], x, yy + S(8), S(124), S(20));
            Put(g_extraControls.timesSigns[i], x + S(126), yy + S(8), S(14), S(20));
            Put(GetDlgItem(g_window.content, ID_STEP + 2 * i), x + S(144), yy + S(1), S(34), S(32));
            Put(GetDlgItem(g_window.content, ID_TIMES + i), x + S(182), yy + S(3), S(50), S(28));
            Put(GetDlgItem(g_window.content, ID_STEP + 2 * i + 1), x + S(236), yy + S(1), S(34), S(32));
        }
        return ry + (5 + m - 1) / m * S(42) + S(8) - b;
    });
    section(6, [&](int b, Card&) {
        int ry = b + S(14);
        for (int k = 0; k < 2; k++)
            Put(GetDlgItem(g_window.content, ID_WHERE + k), x0 + k * S(138), ry, S(130), S(34));
        Put(g_itemControls.search, x0 + S(292), ry + S(5), S(240), S(24));
        Put(g_itemControls.count, x0 + S(548), ry + S(8), iw - S(548), S(20));
        ry += S(42);
        Put(g_itemControls.hint, x0, ry, iw, S(20));
        ry += S(26);
        Put(g_itemControls.table, x0, ry, iw, S(360));
        ItemWidths(iw);
        ry += S(374);
        Put(g_itemControls.labels[0], x0, ry + S(8), S(120), S(20));
        Put(g_itemControls.newKind, x0 + S(124), ry + S(5), S(150), S(300));
        Put(g_itemControls.newItem, x0 + S(282), ry + S(5), S(300), S(420));
        int x = x0 + S(598);
        if (iw < S(1050)) {
            ry += S(42);
            x = x0 + S(124);
        }
        Put(g_itemControls.labels[1], x, ry + S(8), S(56), S(20));
        Put(g_itemControls.newNumber, x + S(58), ry + S(4), S(56), S(26));
        x += S(130);
        Put(g_itemControls.labels[2], x, ry + S(8), S(66), S(20));
        Put(g_itemControls.newCondition, x + S(68), ry + S(4), S(44), S(26));
        Put(g_itemControls.labels[3], x + S(116), ry + S(8), S(16), S(20));
        x += S(144);
        Put(GetDlgItem(g_window.content, ID_ITEMADD), x, ry, S(150), S(34));
        return ry + S(34) + S(18) - b;
    });
    int total = y + S(4) - top;
    if (apply)
        g_layout.cards = cards;
    else
        g_dwp = keep;
    return total;
}

void BarLayout() {  // the status shares its line with the progress of a job
    RECT rc;
    GetClientRect(g_window.main, &rc);
    int w = rc.right;
    MoveWindow(g_window.status, S(18), S(14), std::max(S(100), w - S(36) - (g_run.busy ? S(350) : 0)), S(20), TRUE);
    MoveWindow(g_window.progress, w - S(350), S(17), S(220), S(12), TRUE);
    MoveWindow(g_window.cancel, w - S(120), S(7), S(104), S(32), TRUE);
}

void Layout() {
    static bool inside;
    if (!g_window.content || inside)
        return;
    inside = true;
    RECT rc;
    GetClientRect(g_window.main, &rc);
    int barH = S(46);
    MoveWindow(g_window.bar, 0, rc.bottom - barH, rc.right, barH, TRUE);
    MoveWindow(g_window.content, 0, 0, rc.right, std::max(0, (int)rc.bottom - barH), TRUE);
    BarLayout();
    int tableH = 0, total = 0;
    for (int pass = 0; pass < 2; pass++) {  // the scroll bar takes width, so measure again once it shows
        RECT cr;
        GetClientRect(g_window.content, &cr);
        int fixed = Arrange(cr.right, 0, false);
        tableH = std::max(S(260), (int)cr.bottom - fixed);
        total = fixed + tableH;
        g_layout.contentHeight = total;
        g_layout.scroll = std::max(0, std::min(g_layout.scroll, total - (int)cr.bottom));
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
        si.nMax = total - 1;
        si.nPage = (UINT)std::max(1L, cr.bottom);
        si.nPos = g_layout.scroll;
        if (total <= cr.bottom)
            si.fMask &= ~SIF_DISABLENOSCROLL;
        SetScrollInfo(g_window.content, SB_VERT, &si, TRUE);
    }
    RECT cr;
    GetClientRect(g_window.content, &cr);
    g_dwp = BeginDeferWindowPos(150);
    Arrange(cr.right, tableH, true);
    if (g_dwp)
        EndDeferWindowPos(g_dwp);
    g_dwp = nullptr;
    RedrawWindow(g_window.content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    inside = false;
}

void Scroll(int to) {
    RECT cr;
    GetClientRect(g_window.content, &cr);
    int old = g_layout.scroll;
    g_layout.scroll = std::max(0, std::min(to, g_layout.contentHeight - (int)cr.bottom));
    if (g_layout.scroll != old)
        Layout();
}
