#include "ui/table_info.h"

#include <windows.h>

#include <string>
#include <utility>
#include <vector>

#include "game/types.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/theme.h"
#include "ui/vehicle_table.h"

int Legend(HDC dc, int w, bool draw) {  // returns the height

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
    HGDIOBJ of = SelectObject(dc, g_theme.font);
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

struct Space {
    game::Area area;
    bool known;
};

static std::vector<Space> g_spaces;
int g_spacesH;

int Spaces(HDC dc, int w, bool draw) {  // returns the height
    int x = 0, y = 0;
    HGDIOBJ of = SelectObject(dc, g_theme.font);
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
        SelectObject(dc, g_theme.fontBold);
        int fw = a.total ? width(free) : 0,
            most = a.total ? width(all) : 0;  // room for the highest number, so that the line does not jump
        SelectObject(dc, g_theme.font);
        int nw = width(name) + S(6), rw = width(rest);
        if (x && x + nw + most + rw > w) {
            x = 0;
            y += S(20);
        }
        text(x, name, s.known ? C_TEXT : C_LOCKED);
        if (a.total) {
            SelectObject(dc, g_theme.fontBold);
            text(x + nw, free, !s.known ? C_LOCKED : a.free ? C_NEW : C_FULL);
            SelectObject(dc, g_theme.font);
        }
        text(x + nw + fw, rest, s.known ? C_MUTED : C_LOCKED);
        x += nw + most + rw + S(24);
    }
    SelectObject(dc, of);
    return y + S(20);
}

void ShowSpaces() {
    std::vector<Space> now;
    if (g_table.snapshot.err.empty())
        for (auto& a : g_table.snapshot.areas) {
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
    g_spaces = std::move(now);
    RECT r;
    GetClientRect(g_listControls.spaces, &r);
    HDC dc = GetDC(g_listControls.spaces);
    int h = Spaces(dc, r.right, false);
    ReleaseDC(g_listControls.spaces, dc);
    if (h != g_spacesH)
        Layout();
    else
        InvalidateRect(g_listControls.spaces, nullptr, FALSE);
}
