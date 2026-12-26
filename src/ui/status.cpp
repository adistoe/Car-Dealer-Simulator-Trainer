#include "ui/status.h"

#include <windows.h>
#include <commctrl.h>

#include <cstdio>
#include <cwchar>
#include <deque>
#include <string>
#include <utility>

#include "ui/controls.h"

void Status(const std::wstring& s) {
    SetWindowTextW(hStatus, s.c_str());
}

static std::deque<std::pair<std::wstring, std::wstring>> g_events;  // activity list; latest events: time and text

void SetCell(HWND list, int row, int column, const std::wstring& t) {
    wchar_t old[512] = L"";
    ListView_GetItemText(list, row, column, old, 512);
    if (t != old)
        ListView_SetItemText(list, row, column, (wchar_t*)t.c_str());
}

void Report(const std::wstring& s) {  // a status that is also kept in the list of events
    Status(s);
    if (!g_events.empty() && g_events.front().second == s)
        return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t at[16];
    swprintf(at, 16, L"%02d:%02d", t.wHour, t.wMinute);
    g_events.push_front({at, s});
    if (g_events.size() > 100)
        g_events.pop_back();
    LVITEMW it{};
    it.mask = LVIF_TEXT;
    it.pszText = (wchar_t*)at;
    ListView_InsertItem(hLog, &it);
    SetCell(hLog, 0, 1, s);
    while (ListView_GetItemCount(hLog) > (int)g_events.size())
        ListView_DeleteItem(hLog, ListView_GetItemCount(hLog) - 1);
}
