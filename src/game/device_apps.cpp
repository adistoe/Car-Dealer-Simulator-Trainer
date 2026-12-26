#include "game/device_apps.h"

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <map>
#include <string>
#include <vector>

#include "game/world.h"

namespace game {

// Both can show additional apps, which the game itself uses for its DLC. For the apps that one of them lacks, the mod
// hands it such an entry; the game then creates the icon and opens the app itself. The game builds the icons anew each
// time a device is opened, so the mod looks at what is there instead of remembering what it did. Then it puts the icons
// of both devices into the same order. Map, camera and emergency refuel are actions of the player rather than apps, so
// they stay on the tablet.
static const struct {
    const wchar_t *path, *name, *title, *plain;
    wchar_t icon;
    float color[4];
    const wchar_t *image, *imageName;
} EXTRA_APPS[] = {{L"/Game/CarDealerSim/UI/InGame/CarShop/WBP_CarShopApplicationWidget",
                   L"WBP_CarShopApplicationWidget_C",
                   L"TOOLTIP_CARSHOP",
                   L"Car Shop",
                   0xF1B9,
                   {0.1384f, 0.2831f, 0.0343f, 1},
                   nullptr,
                   nullptr},
                  {L"/Game/CarDealerSim/UI/InGame/UpgradeApp/WBP_UpgradeApplicationWidget",
                   L"WBP_UpgradeApplicationWidget_C",
                   L"UPGRADES_TITLE",
                   L"Upgrades",
                   0xF35B,
                   {0.0168f, 0.0319f, 0.3231f, 1},
                   nullptr,
                   nullptr},
                  {L"/Game/CarDealerSim/UI/InGame/AutomationApp/WBP_AutomationApp",
                   L"WBP_AutomationApp_C",
                   L"AUTOMATIONAPP_UI_TITLE",
                   L"Automation",
                   0,
                   {0.0448f, 0.0448f, 0.0448f, 1},
                   L"/Game/CarDealerSim/Mechanics/Workers/UI/Textures/DIAL_Automation_icn",
                   L"DIAL_Automation_icn"}};

enum { APP_CARS, APP_UPGRADES, APP_AUTOMATION };

struct FText {
    uint64_t v[2];
};

static FString Wide(const wchar_t* s) {
    int n = (int)wcslen(s) + 1;
    return {s, n, n};
}

// The same order on both devices, row by row: the names of the icons on the tablet and the computer, or one of
// EXTRA_APPS. Icons that only one device has come last in their row, so that they do not shift the others.
static const struct {
    int row;
    const char *tablet, *computer;
    int tabletApp, computerApp;
} APP_ORDER[] = {{0, "Icon_Mails", "Icon_Mail", -1, -1},
                 {0, nullptr, "Icon_CarShop", APP_CARS, -1},
                 {0, nullptr, "Icon_Upgrades", APP_UPGRADES, -1},
                 {0, "Icon_Bank", "Icon_Bank", -1, -1},
                 {0, "Icon_OnlineShop", "Icon_ShopOnline", -1, -1},
                 {0, "Icon_Autofleet", "Icon_Autofleet", -1, -1},
                 {0, "Icon_JunkApp", "Icon_JunkApp", -1, -1},
                 {0, "Icon_MissionLog", "Icon_MissionLog", -1, -1},
                 {0, "Icon_Automation", nullptr, -1, APP_AUTOMATION},
                 {0, "Icon_Camera", nullptr, -1, -1},
                 {0, "Icon_Map", nullptr, -1, -1},
                 {1, "Icon_Wholesale", "Icon_Wholesale", -1, -1},
                 {1, "Icon_Workers", "Icon_Workers", -1, -1},
                 {1, "Icon_ResetCars", "Icon_ListOfCars", -1, -1},
                 {1, "Icon_Tutorials", "Icon_Tutorials", -1, -1},
                 {1, "Icon_CarStatistics", "Icon_CarStatistics", -1, -1},
                 {1, "Icon_ShoppingList", "Icon_ShoppingList", -1, -1},
                 {1, "Icon_Dealership", "Icon_Dealership", -1, -1},
                 {1, "Icon_Marketing", "Icon_Marketing", -1, -1},
                 {1, "Icon_Refuel", nullptr, -1, -1},
                 {1, nullptr, "Icon_Brand", -1, -1}};

static Obj FindApp(Obj icons, const wchar_t* cls) {  // the icon of an additional app
    MapView m(FindProp(ClassOf(icons), "DlcApplications"), icons);
    if (!m.ok || PropSize(m.valProp) != 40)
        return nullptr;
    for (auto& i : m.items)
        if (NameStr(*(FName*)(i.second + 16)) == A(cls))
            return *(Obj*)i.first;
    return nullptr;
}

static bool Children(Obj box, std::vector<Obj>& r) {
    Obj p = FindProp(ClassOf(box), "Slots");
    if (!p || PropSize(p) != 16)
        return false;
    FArray& a = *(FArray*)(box + PropOff(p));
    r.clear();
    if (a.num < 0 || a.num > 64)
        return false;
    for (int i = 0; i < a.num; i++) {
        Obj slot = ((Obj*)a.data)[i], c = nullptr;
        if (!Alive(slot) || !Get(slot, "Content", c) || !Alive(c))
            return false;
        r.push_back(c);
    }
    return true;
}

// Returns false if the icons had to be moved or are not known; the caller limits how often that is tried.
static bool SortApps(Obj icons, bool computer) {
    Obj box[2] = {};
    std::vector<Obj> now[2], want[2], last[2];  // upper and lower row
    if (!Get(icons, "HorizontalBox_1", box[0]) || !Get(icons, "HorizontalBox", box[1]) || !Alive(box[0]) ||
        !Alive(box[1]) || !Children(box[0], now[0]) || !Children(box[1], now[1])) {
        Log("apps: icons of the %s not readable, order unchanged", computer ? "computer" : "tablet");
        return false;
    }
    auto shown = [&](Obj o) {
        return std::count(now[0].begin(), now[0].end(), o) || std::count(now[1].begin(), now[1].end(), o);
    };
    auto placed = [&](Obj o) {
        for (auto* l : {&want[0], &want[1], &last[0], &last[1]})
            if (std::count(l->begin(), l->end(), o))
                return true;
        return false;
    };
    for (auto& a : APP_ORDER) {
        const char* name = computer ? a.computer : a.tablet;
        int extra = computer ? a.computerApp : a.tabletApp;
        Obj o = nullptr;
        if (name) {
            if (!Get(icons, name, o))
                for (auto& row : now)
                    for (Obj i : row)
                        if (NameStr(NameOf(i)) == name)
                            o = i;  // not every icon is a variable of the widget
        } else if (extra >= 0)
            o = FindApp(icons, EXTRA_APPS[extra].name);
        bool both = (a.tablet || a.tabletApp >= 0) && (a.computer || a.computerApp >= 0);
        if (o && shown(o) && !placed(o))
            (both ? want : last)[a.row].push_back(o);
    }
    if (want[0].size() + want[1].size() < 6) {
        Log("apps: icons of the %s unknown, order unchanged", computer ? "computer" : "tablet");
        return false;
    }
    for (int r = 0; r < 2; r++)
        for (Obj o : now[r])
            if (!placed(o))
                want[r].push_back(o);  // apps of other DLCs stay in their row
    for (int r = 0; r < 2; r++)
        want[r].insert(want[r].end(), last[r].begin(), last[r].end());
    if (want[0] == now[0] && want[1] == now[1])
        return true;
    for (int r = 0; r < 2; r++)
        if (!Call(box[r], "AddChild").ok)
            return false;

    struct Icon {
        Obj o;
        bool enabled = true, focus = false;
        uint8_t news = 1;
    };

    std::vector<Icon> all;  // adding an icon again resets these
    for (int r = 0; r < 2; r++)
        for (Obj o : want[r]) {
            Icon i;
            i.o = o;
            Obj button = nullptr, box2 = nullptr;
            if (Get(o, "WidgetButton", button) && Alive(button)) {
                Call c(button, "GetIsEnabled");
                c.run();
                if (c.ok)
                    i.enabled = c.outBool("ReturnValue");
            }
            if (Get(o, "NewsBox", box2) && Alive(box2)) {
                Call c(box2, "GetVisibility");
                c.run();
                if (c.ok)
                    i.news = c.out<uint8_t>("ReturnValue");
            }
            Call f(o, "HasAnyUserFocus");
            if (f.ok) {
                f.run();
                i.focus = f.ok && f.outBool("ReturnValue");
            }
            all.push_back(i);
        }
    for (auto& i : all)
        Call(i.o, "RemoveFromParent").run();
    for (int r = 0; r < 2; r++)
        for (Obj o : want[r]) {
            Call c(box[r], "AddChild");
            c.in("Content", o).run();
            if (!c.ok)
                Log("apps: %s", c.err.c_str());
        }
    for (auto& i : all) {
        Obj box2 = nullptr;
        if (!i.enabled)
            Call(i.o, "SetInteractable").in("IsEnabled", false).run();
        if (Get(i.o, "NewsBox", box2) && Alive(box2))
            Call(box2, "SetVisibility").in("InVisibility", i.news).run();
        if (i.focus)
            Call(i.o, "SetFocus").run();
    }
    Log("apps: icons of the %s sorted", computer ? "computer" : "tablet");
    return false;
}

static void AddApp(const World& w, Obj icons, int k) {
    auto& a = EXTRA_APPS[k];
    auto fail = [&](const std::string& e) { Log("apps: %ls not added: %s", a.plain, e.c_str()); };
    FName path{}, name{}, table{};
    if (!MakeName(w, A(a.path), path) || !MakeName(w, A(a.name), name) ||
        !MakeName(w, "/Game/CarDealerSim/Core/LOCKIT_KEYS.LOCKIT_KEYS", table))
        return fail("names");
    MapView have(FindProp(ClassOf(icons), "DlcApplications"), icons);
    if (!have.ok || PropSize(have.valProp) != 40)
        return fail("app list not readable");
    Obj cls = FindClass("DLCComputerApplicationSupportDataAsset");
    if (!cls || !w.gameplay || !w.textLib)
        return fail("class not found");
    Call mk(w.gameplay, "SpawnObject");
    mk.in("ObjectClass", cls).in("Outer", icons).run();
    Obj d = mk.out<Obj>("ReturnValue");
    if (!mk.ok || !Alive(d))
        return fail(mk.err);
    // Texts are moved over as they are; the reference the game counted for the result now belongs to the entry.
    wchar_t sign[2] = {a.icon, 0};
    Call ic(w.textLib, "Conv_StringToText");
    ic.in("InString", FString{sign, a.icon ? 2 : 1, 2}).run();
    FText icon = ic.out<FText>("ReturnValue");
    if (!ic.ok)
        return fail(ic.err);
    Call ti(w.textLib, "TextFromStringTable");
    ti.in("TableId", table).in("Key", Wide(a.title)).run();
    FText title = ti.out<FText>("ReturnValue");
    if (!ti.ok) {
        Call p(w.textLib, "Conv_StringToText");
        p.in("InString", Wide(a.plain)).run();
        title = p.out<FText>("ReturnValue");
        if (!p.ok)
            return fail(p.err);
    }

    struct SoftClass {
        int32_t weak[2];
        FName path, name;
        FString sub;
    } app{{-1, 0}, path, name, {}};

    if (a.image) {
        FName ip{}, in_{};
        if (!MakeName(w, A(a.image), ip) || !MakeName(w, A(a.imageName), in_) ||
            !Set(d, "IconTexture", SoftClass{{-1, 0}, ip, in_, {}}))
            return fail("icon");
    }

    struct Color {
        float v[4];
    } color;

    memcpy(&color, a.color, sizeof(color));
    if (!Set(d, "ApplicationWidget", app) || !Set(d, "IconText", icon) || !Set(d, "ApplicationName", title) ||
        !Set(d, "BackgroundColor", color) || !Set(d, "IconSize", 62.0f) || !SetBool(d, "bDisplayOnTablet", true) ||
        !SetBool(d, "bDisplayOnComputer", true))
        return fail("entry has a different layout");
    Call add(icons, "AddDlcAppIcon");
    add.in("DLCApplication", d).run();
    if (!add.ok)
        return fail(add.err);
    Log("apps: %ls added", a.plain);
}

// One open device. tries: how often in a row something was missing or in the wrong place, so that a game version in
// which this does not work is left alone.
struct Device {
    Obj widget = nullptr;
    int tries = 0;
};

static void DeviceTick(const World& w, Device& d, Obj widget, const char* iconsName, bool computer,
                       const std::vector<int>& apps) {
    Obj icons = nullptr;
    if (!widget || !Alive(widget)) {
        d = {};
        return;
    }
    if (d.widget != widget)
        d = {widget, 0};
    if (d.tries >= 8 || !Get(widget, iconsName, icons) || !Alive(icons))
        return;
    bool complete = true;
    for (int k : apps)
        if (!FindApp(icons, EXTRA_APPS[k].name)) {
            complete = false;
            AddApp(w, icons, k);
        }
    if (!SortApps(icons, computer))
        complete = false;
    if (complete)
        d.tries = 0;
    else
        d.tries++;
}

void AppsTick() {
    static Device tablet;
    static std::map<Obj, Device> computers;
    World w;
    std::string err;
    if (!FindWorld(w, err))
        return;
    Obj pawn = PlayerPawn(w), tab = nullptr;
    if (pawn)
        Get(pawn, "TabletWidget", tab);
    DeviceTick(w, tablet, tab, "WBP_TabletIcons", false, {APP_CARS, APP_UPGRADES});
    bool robots = false;
    if (g_track.economy.alive())
        GetBool(g_track.economy.o, "HasAutomationRobtics", robots);
    std::vector<int> apps;
    if (robots)
        apps.push_back(APP_AUTOMATION);  // the tablet shows it only then, too
    for (auto& k : g_track.computers)
        if (k.alive()) {
            Obj desk = nullptr;
            Get(k.o, "WidgetInstance", desk);
            DeviceTick(w, computers[k.o], desk, "WBP_TaskbarWidget", true, apps);
        }
}

}  // namespace game
