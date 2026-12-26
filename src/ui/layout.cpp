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
// Controls get their places in Arrange(); nothing is placed when they are created.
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

// Where the sections are placed
struct Area {
    int panel;        // width of the whole panel
    int left, width;  // the content of the cards
    bool apply;       // place the controls, not only measure
};

static int Margin() {
    return S(16);
}

// The functions below return the height they need.
static int PlaceTitleBar(const Area& a, int y) {
    Put(g_window.title, Margin() + S(2), y + S(12), S(340), S(32));
    Put(g_window.version, Margin() + S(3), y + S(44), S(240), S(18));
    int bx = a.panel - Margin();
    bx -= S(116);
    Put(GetDlgItem(g_window.content, ID_RELOAD), bx, y + S(20), S(116), S(34));
    bx -= S(124);
    Put(GetDlgItem(g_window.content, ID_DIAG), bx, y + S(20), S(116), S(34));
    bx -= S(154);
    Put(GetDlgItem(g_window.content, ID_RESET), bx, y + S(20), S(146), S(34));
    bx -= S(180);
    Put(g_window.language, bx, y + S(24), S(172), S(300));
    int lw = a.panel < S(1010) ? 0 : S(90);  // no room for the label in a narrow window
    bx -= lw + S(6);
    Put(g_window.languageLabel, bx, y + S(28), lw, S(20));
    return S(74);
}

// The search, the filter and the button for unrepaired vehicles; they get a line of their own in a narrow window.
static void PlaceTableFilter(const Area& a, int y, bool wide) {
    int sw = std::min(S(260), a.width / 3);
    Put(g_listControls.count, a.left + S(134), y + S(17), a.width - S(134) - sw - S(60) - (wide ? S(326) + S(208) : 0),
        S(20));
    int lx = wide ? a.panel - a.left - sw - S(38) - S(518) : a.left, ly = wide ? y : y + S(38);
    Put(GetDlgItem(g_window.content, ID_WORN), lx, ly + S(10), S(176), S(30));
    Put(g_listControls.limitLabel, lx + S(184), ly + S(17), S(42), S(20));
    Put(g_listControls.limit, lx + S(228), ly + S(13), S(40), S(24));
    Put(g_listControls.limitUnit, lx + S(272), ly + S(17), S(16), S(20));
    Put(g_listControls.filter, wide ? a.panel - a.left - sw - S(38) - S(208) : a.panel - a.left - S(200), ly + S(13),
        S(200), S(300));
    Put(g_listControls.search, a.panel - a.left - sw - S(38), y + S(13), sw, S(24));
    Put(GetDlgItem(g_window.content, ID_CLEAR), a.panel - a.left - S(32), y + S(10), S(32), S(30));
}

static int PlaceVehicleTable(const Area& a, int y, int tableH, std::vector<Card>& cards) {
    bool wide = a.width >= S(1180);
    int th = wide ? S(50) : S(88);
    HDC dc = GetDC(g_window.content);
    int lh = Legend(dc, a.width, false), sh = Spaces(dc, a.width, false);
    ReleaseDC(g_window.content, dc);
    const int head = th, spaces = sh + S(18);
    th += spaces;
    Card c{{Margin(), y, a.panel - Margin(), y + th + tableH}, head, {}};
    Put(g_listControls.title, a.left, y + S(14), S(130), S(24));
    PlaceTableFilter(a, y, wide);
    Put(g_listControls.spaces, a.left, y + head + S(9), a.width, sh);
    if (a.apply)
        g_spacesH = sh;
    Put(g_listControls.table, Margin() + 1, y + th, a.panel - 2 * Margin() - 2, std::max(tableH - lh - S(18), S(40)));
    Put(g_listControls.legend, a.left, y + th + tableH - lh - S(8), a.width, lh);
    cards.push_back(c);
    return th + tableH + S(14);
}

// Section 7: activity and sale queue
static int PlaceActivity(const Area& a, int b, Card&) {
    bool wide = a.width >= S(1180);
    int ry = b + S(14), w = wide ? a.width * 62 / 100 : a.width, h = S(190), log = wide ? a.width - w - S(16) : a.width;
    Put(g_activityControls.table, a.left, ry, w, h);
    int by = ry + h + S(12), x = a.left;
    for (int k : {(int)ID_QDROP, (int)ID_QFIRST, (int)ID_QPAUSE}) {
        int bw = S(k == ID_QDROP ? 220 : 160);
        Put(GetDlgItem(g_window.content, k), x, by, bw, S(34));
        x += bw + S(8);
    }
    if (wide)
        Put(g_activityControls.log, a.left + w + S(16), ry, log, h);
    else {
        Put(g_activityControls.log, a.left, by + S(46), a.width, S(130));
        by += S(142);
    }
    if (a.apply)
        ActWidths(w, log);
    return by + S(34) + S(18) - b;
}

// Section 0: edit vehicles
static int PlaceEdit(const Area& a, int b, Card& c) {
    int ry = b + S(16);
    Put(g_editControls.scopeLabel, a.left, ry + S(8), S(120), S(20));
    int w0 = S(170), w1 = S(150), w2 = std::max(S(230), std::min(S(400), a.width - S(124) - w0 - w1 - S(16))),
        sx = a.left + S(124);
    Put(g_editControls.scope[0], sx, ry, w0, S(36));
    Put(g_editControls.scope[1], sx + w0 + S(8), ry, w1, S(36));
    Put(g_editControls.scope[2], sx + w0 + w1 + S(16), ry, w2, S(36));
    int t = ry + S(58), gap = S(32), A = std::max(S(410), a.width * 46 / 100), B = (a.width - A - 2 * gap) / 2;
    int xa = a.left, xb = a.left + A + gap, xc = xb + B + gap, half = A / 2;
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
}

// Returns where the last line of the showroom options starts.
static int PlaceShowroom(const Area& a, int ry) {
    Put(g_showroomControls.keepFull, a.left, ry + S(2), S(300), S(24));
    int x = a.left + S(312);
    if (a.width < S(1240)) {
        ry += S(34);
        x = a.left;
    }
    const int label[3] = {S(82), S(60), S(50)}, box[3] = {S(200), S(210), S(150)};
    HWND b3[3] = {g_showroomControls.order, g_showroomControls.model, g_showroomControls.color};
    for (int i = 0; i < 3; i++) {
        if (x + label[i] + box[i] > a.left + a.width) {
            ry += S(34);
            x = a.left;
        }
        Put(g_showroomControls.labels[i], x, ry + S(4), label[i], S(20));
        Put(b3[i], x + label[i], ry, box[i], S(420));
        x += label[i] + box[i] + S(16);
    }
    return ry;
}

// Section 4: put up for sale
static int PlaceSale(const Area& a, int b, Card&) {
    int ry = b + S(14);
    Put(g_adControls.hint, a.left, ry, a.width, S(20));
    ry += S(32);
    Put(g_adControls.rangeLabel, a.left, ry + S(8), S(76), S(20));
    Put(g_adControls.range, a.left + S(80), ry + S(4), S(300), S(300));
    if (SendMessageW(g_adControls.range, CB_GETCURSEL, 0, 0) == game::PRICE_OWN)
        Put(g_adControls.price, a.left + S(388), ry + S(4), S(110), S(24));
    else
        Hide(g_adControls.price);
    int bw = S(182), sx = a.left + S(514);
    if (sx + 4 * (bw + S(8)) > a.left + a.width + S(8)) {
        ry += S(42);
        sx = a.left;
        bw = std::min(bw, (a.width - S(24)) / 4);
    }
    for (int k : {(int)ID_SALE, (int)ID_EDITAD, (int)ID_OFFSALE, (int)ID_LOADAD}) {
        Put(GetDlgItem(g_window.content, k), sx, ry - S(2), bw, S(36));
        sx += bw + S(8);
    }
    ry += S(46);
    HWND opt[6] = {g_adControls.fixed,    g_adControls.leasing, g_adControls.online,
                   g_adControls.warranty, g_adControls.park,    g_adControls.photos};
    int n = std::max(1, std::min(4, a.width / S(330))), colW = a.width / n;
    for (int i = 0; i < 6; i++)
        Put(opt[i], a.left + (i % n) * colW, ry + (i / n) * S(28), colW - S(12), S(24));
    ry += (6 + n - 1) / n * S(28) + S(14);
    ry = PlaceShowroom(a, ry);
    return ry + S(30) + S(14) - b;
}

// Section 5: spawn a vehicle
static int PlaceSpawn(const Area& a, int b, Card&) {
    int ry = b + S(14), gap = S(16), n = a.width >= S(1000) ? 4 : 2, w = (a.width - (n - 1) * gap) / n;
    Put(g_spawnControls.hint, a.left, ry, a.width, S(20));
    ry += S(30);
    HWND label[4] = {g_spawnControls.brandLabel, g_spawnControls.modelLabel, g_spawnControls.colorLabel,
                     g_spawnControls.zoneLabel},
         box[4] = {g_spawnControls.brand, g_spawnControls.model, g_spawnControls.color, g_spawnControls.zone};
    for (int i = 0; i < 4; i++) {
        int x = a.left + (i % n) * (w + gap), yy = ry + (i / n) * S(60);
        Put(label[i], x, yy, w, S(20));
        Put(box[i], x, yy + S(22), w, S(i == 2 ? 560 : 420));
    }
    ry += 4 / n * S(60) + S(6);
    Put(GetDlgItem(g_window.content, ID_SPAWN), a.left, ry, S(210), S(38));
    return ry + S(38) + S(18) - b;
}

// Automatic selling, in one line or two. Returns the height.
static int PlaceAutoSell(const Area& a, int ry) {
    int n = a.width >= S(1180) ? 4 : 2, colW = n == 4 ? S(290) : a.width / 2;
    HWND au[2] = {g_tradeControls.sellSite, g_tradeControls.sellOnline};
    for (int i = 0; i < 4; i++) {
        int x = a.left + (i % n) * colW, yy = ry + (i / n) * S(32);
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
    return (n == 4 ? 1 : 2) * S(32);
}

// Section 1: trading and balance
static int PlaceTrade(const Area& a, int b, Card&) {
    int ry = b + S(18);
    Put(g_tradeControls.talkLabel, a.left, ry + S(5), S(130), S(20));
    Put(g_tradeControls.talk, a.left + S(134), ry, S(280), S(300));
    Put(g_tradeControls.buying, a.left + S(434), ry + S(2), S(110), S(24));
    Put(g_tradeControls.selling, a.left + S(548), ry + S(2), S(120), S(24));
    if (a.width > S(960))
        Put(g_tradeControls.talkHint, a.left + S(684), ry + S(5), a.width - S(684), S(20));
    else
        Hide(g_tradeControls.talkHint);
    ry += S(46);
    ry += PlaceAutoSell(a, ry);
    Put(g_tradeControls.sellHint, a.left, ry, a.width, S(20));
    ry += S(36);
    Put(g_tradeControls.balance, a.left, ry + S(7), S(250), S(20));
    Put(g_tradeControls.money, a.left + S(254), ry + S(2), S(160), S(28));
    Put(GetDlgItem(g_window.content, ID_SETMONEY), a.left + S(426), ry, S(190), S(34));
    return ry + S(34) + S(20) - b;
}

// Section 2: contracts and offers
static int PlaceDeals(const Area& a, int b, Card&) {
    int n = std::max(1, std::min(3, a.width / S(490))), colW = a.width / n, ry = b + S(16);
    for (int k = 0; k <= game::DEALS; k++) {
        int x = a.left + (k % n) * colW, yy = ry + (k / n) * S(42);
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
}

// Section 3: player and extras
static int PlaceExtras(const Area& a, int b, Card&) {
    int ry = b + S(14);
    Put(g_extraControls.hint, a.left, ry, a.width, S(20));
    ry += S(30);
    HWND ex[9] = {g_extraControls.tablet,     g_extraControls.trucks,    g_extraControls.endlessFuel,
                  g_extraControls.strongWash, g_extraControls.fullSpeed, g_extraControls.odometer,
                  g_extraControls.safes,      g_extraControls.lockpicks, g_extraControls.unlock};
    int n = std::max(1, std::min(4, a.width / S(360))), colW = a.width / n;
    for (int i = 0; i < 9; i++)
        Put(ex[i], a.left + (i % n) * colW, ry + (i / n) * S(30), colW - S(12), S(24));
    ry += (9 + n - 1) / n * S(30) + S(10);
    int m = std::max(1, a.width >= S(1550) ? 5 : std::min(3, a.width / S(310))), w3 = a.width / m;
    for (int i = 0; i < 5; i++) {
        int x = a.left + (i % m) * w3, yy = ry + (i / m) * S(42);
        Put(g_extraControls.timesLabels[i], x, yy + S(8), S(124), S(20));
        Put(g_extraControls.timesSigns[i], x + S(126), yy + S(8), S(14), S(20));
        Put(GetDlgItem(g_window.content, ID_STEP + 2 * i), x + S(144), yy + S(1), S(34), S(32));
        Put(GetDlgItem(g_window.content, ID_TIMES + i), x + S(182), yy + S(3), S(50), S(28));
        Put(GetDlgItem(g_window.content, ID_STEP + 2 * i + 1), x + S(236), yy + S(1), S(34), S(32));
    }
    return ry + (5 + m - 1) / m * S(42) + S(8) - b;
}

// Returns where the last line of the fields starts.
static int PlaceNewItem(const Area& a, int ry) {
    Put(g_itemControls.labels[0], a.left, ry + S(8), S(120), S(20));
    Put(g_itemControls.newKind, a.left + S(124), ry + S(5), S(150), S(300));
    Put(g_itemControls.newItem, a.left + S(282), ry + S(5), S(300), S(420));
    int x = a.left + S(598);
    if (a.width < S(1050)) {
        ry += S(42);
        x = a.left + S(124);
    }
    Put(g_itemControls.labels[1], x, ry + S(8), S(56), S(20));
    Put(g_itemControls.newNumber, x + S(58), ry + S(4), S(56), S(26));
    x += S(130);
    Put(g_itemControls.labels[2], x, ry + S(8), S(66), S(20));
    Put(g_itemControls.newCondition, x + S(68), ry + S(4), S(44), S(26));
    Put(g_itemControls.labels[3], x + S(116), ry + S(8), S(16), S(20));
    x += S(144);
    Put(GetDlgItem(g_window.content, ID_ITEMADD), x, ry, S(150), S(34));
    return ry;
}

// Section 6: inventory and storage
static int PlaceItems(const Area& a, int b, Card&) {
    int ry = b + S(14);
    for (int k = 0; k < 2; k++)
        Put(GetDlgItem(g_window.content, ID_WHERE + k), a.left + k * S(138), ry, S(130), S(34));
    Put(g_itemControls.search, a.left + S(292), ry + S(5), S(240), S(24));
    Put(g_itemControls.count, a.left + S(548), ry + S(8), a.width - S(548), S(20));
    ry += S(42);
    Put(g_itemControls.hint, a.left, ry, a.width, S(20));
    ry += S(26);
    Put(g_itemControls.table, a.left, ry, a.width, S(360));
    ItemWidths(a.width);
    ry += S(374);
    ry = PlaceNewItem(a, ry);
    return ry + S(34) + S(18) - b;
}

struct Section {
    int number;
    int (*place)(const Area& a, int b, Card& c);  // b: below the heading
};

// From top to bottom
static const Section SECTIONS[] = {{7, PlaceActivity}, {0, PlaceEdit},  {4, PlaceSale},   {5, PlaceSpawn},
                                   {1, PlaceTrade},    {2, PlaceDeals}, {3, PlaceExtras}, {6, PlaceItems}};

// The heading of a section and, if it is open, its content
static int PlaceSection(const Area& a, int y, const Section& s, std::vector<Card>& cards) {
    const int head = S(48), M = Margin();
    Card c{{M, y, a.panel - M, y + head}, head, {}};
    Put(g_window.sections[s.number], M + 1, y + 1, a.panel - 2 * M - 2, head - 2);
    if (g_layout.open[s.number])
        c.r.bottom += s.place(a, y + head, c);
    else
        for (HWND h : g_controlGroups.sections[s.number])
            Hide(h);
    cards.push_back(c);
    return c.r.bottom - y + S(12);
}

// Returns the height of everything for this width; places the controls only if apply is set.
static int Arrange(int cw, int tableH, bool apply) {
    HDWP keep = g_dwp;
    if (!apply)
        g_dwp = nullptr;
    const int left = Margin() + S(20), top = apply ? -g_layout.scroll : 0;
    const Area a{cw, left, std::max(cw - 2 * left, S(600)), apply};
    std::vector<Card> cards;
    int y = top;
    y += PlaceTitleBar(a, y);
    y += PlaceVehicleTable(a, y, tableH, cards);
    for (const Section& s : SECTIONS)
        y += PlaceSection(a, y, s, cards);
    if (apply)
        g_layout.cards = std::move(cards);
    else
        g_dwp = keep;
    return y + S(4) - top;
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
