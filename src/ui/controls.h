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

extern HWND g_wnd, hList, hStatus, hBar, hParts, hLang, hZone, hTalk, hColor, hTick;

extern HWND hWash, hBody, hRepair, hPlates, hFuel, hKm, hOdo, hPhoto, hEndless, hSoap, hAccel, hRep, hSpeed, hJump,
    hCrowd, hTrip, hMoney, hBalance, hHold, hTablet, hDeal[game::DEALS];

extern HWND g_content, g_bar, hTitle, hSub, hLangLabel, hListTitle, hCount, hCancel, hScope[3], hSec[8], hScopeLabel,
    hHeadRepair, hHeadTele, hHeadPaint, hPartsLabel, hZoneLabel, hColorLabel, hColorNote, hTalkLabel, hTalkHint,
    hExtraHint, hDealName[game::DEALS], hTimesLabel[5], hTimesX[5];

extern std::vector<HWND> g_secCtl[8];   // controls of each section, hidden while it is folded
extern std::set<HWND> g_onBg, g_muted;  // texts on the window background / in grey
extern BOOL(WINAPI* pSetWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);
extern BOOL(WINAPI* pRemoveWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR);
extern LRESULT(WINAPI* pDefSubclassProc)(HWND, UINT, WPARAM, LPARAM);
extern HRESULT(WINAPI* pSetWindowTheme)(HWND, LPCWSTR, LPCWSTR);

extern HWND hSearch, hRange, hRangeLabel, hSaleHint, hFixed, hLeasing, hOnline, hWarranty, hSalePark, hSalePhotos,
    hPrice, hLimit, hLimitLabel, hLimitUnit, hBuying, hSelling;

extern HWND hBrand, hModel, hNewColor, hNewZone, hSpawnHint, hBrandLabel, hModelLabel, hNewColorLabel, hNewZoneLabel;
extern HWND hActs, hLog;
extern HWND g_hot;  // button under the mouse

// Controls whose text follows the selected language
extern std::vector<std::pair<HWND, std::wstring>> g_texts;

// Filter next to the search field
extern HWND hFilter, hSellSite, hSellOnline, hHaggle, hHaggleLabel, hSellMin, hSellMinLabel, hSellMinUnit, hSellHint,
    hShow, hShowBy, hShowModel, hShowColor, hShowLabel[3], hTrucks, hSafes, hPicks, hUnlock;

// hCell: the field over a cell while it is edited
extern HWND hItems, hCell, hItemHint, hItemSearch, hItemCount, hNewKind, hNewItem, hNewNum, hNewCond, hItemText[4];

// The colors of the table and how to lock a vehicle, below the table. Items that do not fit go to the next line.
extern HWND hLegend;

// Free spaces of every parking area, above the table. An area that is not loaded keeps its last known numbers in gray.
extern HWND hSpaces;

HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec = -1, DWORD ex = 0, HWND parent = nullptr);

HWND TCtl(const wchar_t* cls, const wchar_t* text, DWORD st, int id, int sec = -1);
bool IsOn(HWND h);
int Field(HWND h, int empty, int least, int most);
HWND Head(const wchar_t* text, int sec);
HWND Muted(const wchar_t* text, int sec, DWORD st = SS_LEFT);
HWND Pill(const wchar_t* text, int id, int sec);
