#include "ui/zone_lists.h"

#include <windows.h>

#include <string>
#include <vector>

#include "core/settings.h"
#include "game/types.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/table_info.h"
#include "ui/vehicle_table.h"

ZoneLists g_zones;

void FillZones() {
    ShowSpaces();
    auto fill = [](HWND box, std::vector<int>& known, std::vector<std::wstring>& shown, const wchar_t* key,
                   bool parkingOnly) {
        if (SendMessageW(box, CB_GETDROPPEDSTATE, 0, 0))
            return;
        int sel = (int)SendMessageW(box, CB_GETCURSEL, 0, 0),
            keep = sel >= 0 && sel < (int)known.size() ? known[sel] : IniInt(key, 0), now = 0;
        std::vector<int> zones{game::ZONE_POSITION};
        std::vector<std::wstring> names{ZoneName(game::ZONE_POSITION)};
        for (auto& a : g_table.snapshot.areas) {
            if (a.type == game::PLACE_SHOWROOM || (parkingOnly && a.type > game::ZONE_TUNING))
                continue;
            zones.push_back(a.type);
            names.push_back(ZoneName(a.type) + L" \u2013 " +
                            (a.type >= game::PLACE_OFFICE ? T(a.free ? L"free" : L"occupied")
                             : a.total ? T(L"{0} of {1} free", {std::to_wstring(a.free), std::to_wstring(a.total)})
                                       : T(a.type == game::PLACE_TRANSPORTER ? L"without trailer"
                                           : a.remote                        ? L"far away, is loaded first"
                                                                             : L"too far away")));
        }
        if (names == shown && sel >= 0)
            return;
        shown = names;
        known = zones;
        SendMessageW(box, CB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < zones.size(); i++) {
            SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)names[i].c_str());
            if (zones[i] == keep)
                now = (int)i;
        }
        SendMessageW(box, CB_SETCURSEL, now, 0);
    };
    static std::vector<std::wstring> a, b;
    fill(g_editControls.zone, g_zones.teleport, a, L"TeleportTarget", false);
    fill(g_spawnControls.zone, g_zones.spawn, b, L"SpawnTarget", true);
}
