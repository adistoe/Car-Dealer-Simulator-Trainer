// The controls of the window and helpers to create them.
#pragma once
#include <windows.h>
#include <commctrl.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/contracts.h"

// ID_STEP: minus and plus of each number field; ID_DEAL: less, more and new for each offer
enum {
    ID_SPAWN = 60,
    ID_BRAND,
    ID_MODEL,
    ID_NEWCOLOR,
    ID_NEWZONE,
    ID_LIST = 100,
    ID_REFRESH,
    ID_DIAG,
    ID_RELOAD,
    ID_SEL,
    ID_ALL,
    ID_TELEPORT,
    ID_ZONE,
    ID_PARTS,
    ID_CHECK,
    ID_CANCEL_JOB,
    ID_CURRENT,
    ID_LANG,
    ID_ODO,
    ID_HAGGLE,
    ID_TALK,
    ID_EXTRA,
    ID_MONEY,
    ID_SETMONEY,
    ID_TIMES,
    ID_STEP = ID_TIMES + 5,
    ID_HOLD = ID_STEP + 10,
    ID_DEAL,
    ID_COLOR = ID_DEAL + 3 * game::DEALS,
    ID_PAINT,
    ID_TICKALL,
    ID_SCOPE,
    ID_SECTION = ID_SCOPE + 3,
    ID_RESET = ID_SECTION + 8,
    ID_SEARCH,
    ID_CLEAR,
    ID_SALE,
    ID_SALEOPT,
    ID_RANGE,
    ID_EDITAD,
    ID_OFFSALE,
    ID_LOADAD,
    ID_PRICE,
    ID_WORN,
    ID_LIMIT,
    ID_FILTER,
    ID_AUTO,
    ID_SELLMIN,
    ID_ITEMS,
    ID_WHERE,
    ID_ITEMSEARCH = ID_WHERE + 2,
    ID_NEWKIND,
    ID_NEWITEM,
    ID_ITEMADD,
    ID_SHOWBY,
    ID_SHOWMODEL,
    ID_SHOWCOLOR,
    ID_ACTS,
    ID_LOG,
    ID_QDROP,
    ID_QFIRST,
    ID_QPAUSE
};

enum { TM_STEP = 1, TM_AFTER, TM_POLL, TM_APPS, TM_NEXT };

// The window, its two panels and what does not belong to a section
struct WindowControls {
    HWND main = nullptr;
    HWND content = nullptr;  // scrolls if the window is too small
    HWND bar = nullptr;      // status bar at the bottom
    HWND title = nullptr;
    HWND version = nullptr;
    HWND languageLabel = nullptr;
    HWND language = nullptr;
    HWND sections[8] = {};  // title rows of the sections
    HWND status = nullptr;
    HWND progress = nullptr;
    HWND cancel = nullptr;
    HWND hot = nullptr;  // button under the mouse
};

extern WindowControls g_window;

// Vehicle table and the row above it
struct ListControls {
    HWND table = nullptr;
    HWND tickAll = nullptr;  // check box in the table header
    HWND title = nullptr;
    HWND count = nullptr;
    HWND limitLabel = nullptr;
    HWND limit = nullptr;  // condition for "Tick unrepaired"
    HWND limitUnit = nullptr;
    HWND filter = nullptr;
    HWND search = nullptr;
    HWND legend = nullptr;  // colors of the table and how to lock a vehicle; items that do not fit go to the next line
    HWND spaces = nullptr;  // free spaces; an area that is not loaded keeps its last known numbers in gray
};

extern ListControls g_listControls;

// Section "Edit vehicles"
struct EditControls {
    HWND scopeLabel = nullptr;
    HWND scope[3] = {};

    HWND repairTitle = nullptr;
    HWND wash = nullptr;
    HWND body = nullptr;
    HWND repair = nullptr;
    HWND plates = nullptr;
    HWND fuel = nullptr;
    HWND mileage = nullptr;
    HWND photos = nullptr;
    HWND partsLabel = nullptr;
    HWND parts = nullptr;

    HWND teleportTitle = nullptr;
    HWND zoneLabel = nullptr;
    HWND zone = nullptr;

    HWND paintTitle = nullptr;
    HWND colorLabel = nullptr;
    HWND color = nullptr;
    HWND colorNote = nullptr;
};

extern EditControls g_editControls;

// Section "Trading and balance"
struct TradeControls {
    HWND talkLabel = nullptr;
    HWND talk = nullptr;  // negotiation range
    HWND buying = nullptr;
    HWND selling = nullptr;
    HWND talkHint = nullptr;

    HWND sellSite = nullptr;
    HWND sellOnline = nullptr;
    HWND haggleLabel = nullptr;
    HWND haggle = nullptr;
    HWND minimumLabel = nullptr;
    HWND minimum = nullptr;
    HWND minimumUnit = nullptr;
    HWND sellHint = nullptr;

    HWND balance = nullptr;
    HWND money = nullptr;  // new balance
};

extern TradeControls g_tradeControls;

// Section "Contracts and offers"
struct DealControls {
    HWND names[game::DEALS] = {};
    HWND times[game::DEALS] = {};
    HWND hold = nullptr;
};

extern DealControls g_dealControls;

// Section "Player and extras"
struct ExtraControls {
    HWND hint = nullptr;
    HWND trucks = nullptr;
    HWND tablet = nullptr;
    HWND endlessFuel = nullptr;
    HWND strongWash = nullptr;
    HWND fullSpeed = nullptr;
    HWND odometer = nullptr;
    HWND safes = nullptr;
    HWND lockpicks = nullptr;
    HWND unlock = nullptr;

    HWND timesLabels[5] = {};
    HWND timesSigns[5] = {};
    HWND reputation = nullptr;
    HWND speed = nullptr;
    HWND jump = nullptr;
    HWND customers = nullptr;
    HWND trips = nullptr;
};

extern ExtraControls g_extraControls;

// Section "Put up for sale": the ad
struct AdControls {
    HWND hint = nullptr;
    HWND rangeLabel = nullptr;
    HWND range = nullptr;
    HWND price = nullptr;
    HWND fixed = nullptr;
    HWND leasing = nullptr;
    HWND online = nullptr;
    HWND warranty = nullptr;
    HWND park = nullptr;
    HWND photos = nullptr;
};

extern AdControls g_adControls;

// Section "Put up for sale": keeping the showroom full
struct ShowroomControls {
    HWND keepFull = nullptr;
    HWND labels[3] = {};
    HWND order = nullptr;
    HWND model = nullptr;
    HWND color = nullptr;
};

extern ShowroomControls g_showroomControls;

// Section "Spawn a vehicle"
struct SpawnControls {
    HWND hint = nullptr;
    HWND brandLabel = nullptr;
    HWND brand = nullptr;
    HWND modelLabel = nullptr;
    HWND model = nullptr;
    HWND colorLabel = nullptr;
    HWND color = nullptr;
    HWND zoneLabel = nullptr;
    HWND zone = nullptr;
};

extern SpawnControls g_spawnControls;

// Section "Inventory and storage"
struct ItemControls {
    HWND search = nullptr;
    HWND count = nullptr;
    HWND hint = nullptr;
    HWND table = nullptr;
    HWND cell = nullptr;  // the field over a cell while it is edited

    HWND labels[4] = {};
    HWND newKind = nullptr;
    HWND newItem = nullptr;
    HWND newNumber = nullptr;
    HWND newCondition = nullptr;
};

extern ItemControls g_itemControls;

// Section "Activity and sale queue"
struct ActivityControls {
    HWND table = nullptr;
    HWND log = nullptr;
};

extern ActivityControls g_activityControls;

// Controls that are treated alike
struct ControlGroups {
    std::vector<HWND> sections[8];                          // controls of each section, hidden while it is folded
    std::set<HWND> onBackground;                            // texts on the window background
    std::set<HWND> muted;                                   // texts in grey
    std::vector<std::pair<HWND, std::wstring>> translated;  // their text follows the selected language
};

extern ControlGroups g_controlGroups;

// Functions of the common controls, version 6. setTheme can be missing.
struct CommonControls {
    BOOL(WINAPI* setSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR) = nullptr;
    BOOL(WINAPI* removeSubclass)(HWND, SUBCLASSPROC, UINT_PTR) = nullptr;
    LRESULT(WINAPI* defSubclassProc)(HWND, UINT, WPARAM, LPARAM) = nullptr;
    HRESULT(WINAPI* setTheme)(HWND, LPCWSTR, LPCWSTR) = nullptr;
};

extern CommonControls g_comctl;

HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec = -1, DWORD ex = 0, HWND parent = nullptr);

HWND TCtl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec = -1);
bool IsOn(HWND h);
int Field(HWND h, int empty, int least, int most);
HWND Head(const wchar_t* text, int sec);
HWND Muted(const wchar_t* text, int sec, DWORD st = SS_LEFT);
HWND Pill(const wchar_t* text, int id, int sec);
