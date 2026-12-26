#include "ui/spawn_options.h"

#include <windows.h>

#include <string>

#include "game/spawn.h"
#include "ui/controls.h"

// Brands and models of the drop-down lists for a new vehicle
static std::wstring BrandText() {
    wchar_t t[64] = L"";
    int i = (int)SendMessageW(g_spawnControls.brand, CB_GETCURSEL, 0, 0);
    if (i >= 0)
        SendMessageW(g_spawnControls.brand, CB_GETLBTEXT, i, (LPARAM)t);
    return t;
}

int SpawnModel() {
    int i = (int)SendMessageW(g_spawnControls.model, CB_GETCURSEL, 0, 0);
    return i < 0 ? -1 : (int)SendMessageW(g_spawnControls.model, CB_GETITEMDATA, i, 0);
}

void FillModels(int select) {
    std::wstring brand = BrandText();
    int now = 0;
    SendMessageW(g_spawnControls.model, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::MODEL_COUNT; i++)
        if (brand == game::MODELS[i].brand) {
            int at = (int)SendMessageW(g_spawnControls.model, CB_ADDSTRING, 0, (LPARAM)game::MODELS[i].name);
            SendMessageW(g_spawnControls.model, CB_SETITEMDATA, at, i);
            if (i == select)
                now = at;
        }
    SendMessageW(g_spawnControls.model, CB_SETCURSEL, now, 0);
}
