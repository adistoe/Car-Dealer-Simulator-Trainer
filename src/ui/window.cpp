#include "ui/window.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/job_state.h"
#include "core/jobs.h"
#include "core/polling.h"
#include "core/sale_queue.h"
#include "core/settings.h"
#include "game/contracts.h"
#include "game/device_apps.h"
#include "game/diagnostics.h"
#include "game/extras.h"
#include "game/photo.h"
#include "game/repair.h"
#include "game/spawn.h"
#include "game/types.h"
#include "lang/lang.h"
#include "ui/activity.h"
#include "ui/controls.h"
#include "ui/create_controls.h"
#include "ui/drawing.h"
#include "ui/items.h"
#include "ui/language.h"
#include "ui/layout.h"
#include "ui/panel.h"
#include "ui/sale_options.h"
#include "ui/spawn_options.h"
#include "ui/status.h"
#include "ui/table_info.h"
#include "ui/theme.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"
#include "ui/zone_lists.h"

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

DWORD WINAPI UiThread(LPVOID ready) {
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
