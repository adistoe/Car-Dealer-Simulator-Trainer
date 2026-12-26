#include "ui/notifications.h"

#include <windows.h>
#include <commctrl.h>

#include <optional>

#include "core/job_state.h"
#include "game/types.h"
#include "lang/lang.h"
#include "ui/activity.h"
#include "ui/controls.h"
#include "ui/items.h"
#include "ui/status.h"
#include "ui/theme.h"
#include "ui/vehicle_table.h"

static bool IsDelete(NMHDR* n) {
    return n->code == LVN_KEYDOWN && ((NMLVKEYDOWN*)n)->wVKey == VK_DELETE;
}

// ---- Inventory and storage

static void SortItems(int column) {
    if (column == COL_DELETE)
        return;
    g_items.sortDown = column == g_items.sort && !g_items.sortDown;
    g_items.sort = column;
    ItemHeaders();
    FillItems();
}

static LRESULT DrawItemRow(NMLVCUSTOMDRAW* d) {
    DWORD st = d->nmcd.dwDrawStage;
    if (st == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW;
    if (st == CDDS_ITEMPREPAINT) {
        bool chosen = ListView_GetItemState(g_itemControls.table, d->nmcd.dwItemSpec, LVIS_SELECTED);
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

static std::optional<LRESULT> OnItemTable(NMHDR* n) {
    if (n->code == LVN_COLUMNCLICK) {
        SortItems(((NMLISTVIEW*)n)->iSubItem);
        return 0;
    }
    if (IsDelete(n)) {
        DeleteItems(ChosenItems());
        return 0;
    }
    if (n->code == NM_CUSTOMDRAW)
        return DrawItemRow((NMLVCUSTOMDRAW*)n);
    return std::nullopt;
}

// ---- Activity

static COLORREF ActivityColor(size_t row) {
    int kind = row < g_acts.size() ? g_acts[row].kind : (int)ACT_READY;
    return kind == ACT_NOW                        ? C_NEW
           : kind == ACT_NEXT || kind == ACT_PLAN ? C_TEXT
           : kind == ACT_WAITING                  ? C_WAIT
                                                  : C_MUTED;
}

static LRESULT OnActivityTable(NMHDR* n) {
    if (n->code == LVN_ITEMCHANGED)
        ShowActButtons();
    if (IsDelete(n)) {
        DropWaiting();
        ShowActivity();
    }
    if (n->code == NM_CUSTOMDRAW) {
        NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)n;
        if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;
        if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
            d->clrText = ActivityColor(d->nmcd.dwItemSpec);
    }
    return 0;
}

// ---- Vehicle table

// Locked vehicles cannot be ticked.
static bool RefusesTick(NMLISTVIEW* v) {
    bool ticks = (v->uChanged & LVIF_STATE) && ((v->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
    if (g_table.filling || !ticks || v->iItem < 0 || v->iItem >= (int)g_table.rows.size())
        return false;
    const game::Car& c = g_table.snapshot.cars[g_table.rows[v->iItem]];
    if (Tickable(c))
        return false;
    Status(T(L"This vehicle is not touched: ") + StateText(c));
    return true;
}

static COLORREF VehicleColor(size_t row) {
    if (row >= g_table.rows.size())
        return C_TEXT;
    const game::Car& c = g_table.snapshot.cars[g_table.rows[row]];
    if (g_run.ids.count(c.id))
        return C_LOCKED;
    switch (c.lock) {
    case game::L_FREE:
        return c.fresh ? C_NEW : C_TEXT;
    case game::L_FOR_SALE:
        return C_SALE;
    case game::L_WAITING:
        return C_WAIT;
    case game::L_BY_USER:
        return C_OWN;
    default:
        return C_LOCKED;
    }
}

static std::optional<LRESULT> DrawVehicleRow(NMLVCUSTOMDRAW* d) {
    if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW;
    if (d->nmcd.dwDrawStage != CDDS_ITEMPREPAINT)
        return std::nullopt;
    d->clrText = VehicleColor(d->nmcd.dwItemSpec);
    d->clrTextBk = d->nmcd.dwItemSpec % 2 ? C_ROW : C_CARD;
    return CDRF_DODEFAULT;
}

static std::optional<LRESULT> OnVehicleTable(NMHDR* n) {
    switch (n->code) {
    case LVN_ITEMCHANGING:
        if (RefusesTick((NMLISTVIEW*)n))
            return TRUE;
        break;
    case LVN_ITEMCHANGED:
        if (!g_table.filling && (((NMLISTVIEW*)n)->uChanged & LVIF_STATE))
            ShowTicks();
        break;
    case NM_RCLICK:
        LockMenu(((NMITEMACTIVATE*)n)->iItem);
        return 0;
    case LVN_COLUMNCLICK:
        SortBy(((NMLISTVIEW*)n)->iSubItem, GetKeyState(VK_SHIFT) < 0);
        return 0;
    case NM_CUSTOMDRAW:
        return DrawVehicleRow((NMLVCUSTOMDRAW*)n);
    }
    return std::nullopt;
}

std::optional<LRESULT> OnNotify(NMHDR* n) {
    if (n->hwndFrom == g_itemControls.table)
        return OnItemTable(n);
    if (n->hwndFrom == g_activityControls.table)
        return OnActivityTable(n);
    if (n->hwndFrom == g_listControls.table)
        return OnVehicleTable(n);
    return std::nullopt;
}
