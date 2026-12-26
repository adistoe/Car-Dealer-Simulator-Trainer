#include "game/items.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/vehicles.h"
#include "game/world.h"

namespace game {

enum { IN_INVENTORY, IN_STORAGE };

static Obj ItemContainer(const World& w, int where, std::string& err) {
    bool loaded = false;
    Obj c = nullptr, pawn = PlayerPawn(w), pc = nullptr;
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded) {
        err = "No save loaded. Load your save first.";
        return nullptr;
    }
    if (where == IN_STORAGE)
        Get(w.gameMode, "BPC_PlayerStorage", c);
    else if (pawn && Get(pawn, "Controller", pc) && Alive(pc))
        Get(pc, "BP_InventoryComp", c);
    if (!Alive(c)) {
        err = "The items cannot be read right now";
        return nullptr;
    }
    return c;
}

static std::wstring ItemName(const World& w, Obj item) {
    struct Text16 {
        uint64_t a, b;
    } t;

    if (!w.textLib || !Get(item, "DisplayName", t))
        return L"";
    Call s(w.textLib, "Conv_TextToString");
    s.in("InText", t).run();
    FString f = s.out<FString>("ReturnValue");
    return s.ok && f.num > 1 ? Str(f) : L"";
}

static int ItemKind(Obj item) {
    uint8_t k = KIND_OTHER;
    if (IsAName(item, "BP_ProductData_TuningPart_C"))
        return KIND_TUNING;
    Get(item, "ProductType", k);
    return k < KIND_TUNING ? k : (int)KIND_OTHER;
}

// Items of the same kind and condition are one row. f gets every single item with its row.
template <class F>
static void EachItem(const World& w, Obj container, std::vector<Item>& rows, F f) {
    static std::map<std::string, Item> known;
    std::map<std::pair<std::string, int>, int> seen;
    Obj idProp = nullptr, conditionProp = nullptr;
    for (Obj stack : Objects(container, "Items"))
        if (Alive(stack))
            for (Obj o : Objects(stack, "ItemInstances")) {
                if (!Alive(o))
                    continue;
                if (!idProp) {
                    idProp = FindProp(ClassOf(o), "ProductID");
                    conditionProp = FindProp(ClassOf(o), "Durability");
                    if (!idProp || !conditionProp)
                        return;
                }  // of the common base class, so valid for all
                std::string id = NameStr(at<FName>(o, PropOff(idProp)));
                int percent = (int)std::lround(at<double>(o, PropOff(conditionProp)) * 100);
                Item& k = known[id];
                if (k.id.empty()) {
                    k.id = id;
                    k.name = ItemName(w, o);
                    if (k.name.empty())
                        k.name = W(id.c_str());
                    k.kind = ItemKind(o);
                    Get(o, "BasePrice", k.price);
                }
                std::string key = id;
                std::wstring name = k.name;
                if (id == "VehicleTrophy" || id == "VehicleKey") {
                    name = ItemName(w, o);
                    key += A(name);
                }  // every one has its own name
                auto p = seen.emplace(std::make_pair(key, percent), (int)rows.size());
                if (p.second) {
                    Item r = k;
                    r.name = name;
                    r.percent = percent;
                    rows.push_back(r);
                }
                rows[p.first->second].count++;
                f(o, rows[p.first->second]);
            }
}

ItemList ReadItems(const World& w, int where) {
    ItemList r;
    std::string err;
    Obj c = ItemContainer(w, where, err);
    if (!c)
        return r;
    EachItem(w, c, r.rows, [](Obj, const Item&) {});
    Call n(c, "GetItemCount"), m(c, "GetCapacity");
    n.run();
    m.run();
    r.used = n.out<int32_t>("Count");
    r.capacity = m.out<int32_t>("Capacity");
    r.ok = n.ok && m.ok;
    return r;
}

static bool SetCondition(Obj item, double v) {
    auto done = [&] {
        double now = -1;
        return Get(item, "Durability", now) && std::fabs(now - v) < 0.005;
    };
    Call(item, "SetDurability").in("InDurability", v).run();
    if (done())
        return true;

    struct Inst {
        Obj type;
        uint8_t* data;
    } c{};

    if (!Get(item, "CustomData", c) || !c.type || !c.data)
        return false;  // the canister works it out from the fuel inside
    Obj fuel = FindProp(c.type, "CurrentFuel", true), most = FindProp(c.type, "MaxFuel", true);
    if (!fuel || !most || PropSize(fuel) != 8 || PropSize(most) != 8)
        return false;
    *(double*)(c.data + PropOff(fuel)) = *(double*)(c.data + PropOff(most)) * v;
    Call(item, "SetDurability").in("InDurability", v).run();
    return done();
}

void RefreshItemWindows() {
    World w;
    std::string e;
    if (!FindWorld(w, e))
        return;
    Obj pawn = PlayerPawn(w), pc = nullptr, hud = nullptr;
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || !Get(pc, "MyHUD", hud) || !Alive(hud))
        return;
    for (Obj wd : Objects(hud, "LayeredWidgets"))
        if (Alive(wd)) {
            if (IsAName(wd, "WBP_InventoryWidget_C"))
                Call(wd, "RefreshItemsView").run();
            else if (IsAName(wd, "WBP_Storage_C"))
                Call(wd, "RefreshTileViews").run();
        }
}

bool EditItems(int where, std::vector<Item>& picks, bool remove, int percent, int limit, int& done, int& failed,
               std::string& err) {
    World w;
    if (!FindWorld(w, err))
        return false;
    Obj c = ItemContainer(w, where, err);
    if (!c)
        return false;
    std::vector<Item> rows;
    std::vector<std::pair<Obj, Item*>> todo;
    EachItem(w, c, rows, [&](Obj o, const Item& r) {
        for (auto& p : picks)
            if (p.count > 0 && (int)todo.size() < limit && p.id == r.id && p.percent == r.percent && p.name == r.name) {
                p.count--;
                todo.push_back({o, &p});
                break;
            }
    });
    for (auto& t : todo) {
        bool ok;
        if (remove) {
            Call x(c, "RemoveItem");
            x.in("Item", t.first).run();
            ok = x.ok && x.outBool("Success");
        } else
            ok = SetCondition(t.first, percent / 100.0);
        (ok ? done : failed)++;
        if (!ok)
            t.second->count = 0;
    }
    if (todo.empty())
        for (auto& p : picks)
            p.count = 0;  // gone in the meantime
    return true;
}

static std::map<std::string, Weak> g_itemClass;

bool AddItems(int where, const std::string& id, int number, int percent, int& done, std::string& err) {
    World w;
    if (!FindWorld(w, err))
        return false;
    Obj c = ItemContainer(w, where, err);
    if (!c)
        return false;
    auto k = g_itemClass.find(id);
    if (k == g_itemClass.end() || !k->second.alive()) {
        err = "Items of this kind cannot be added";
        return false;
    }
    std::set<Obj> before;
    std::vector<Item> rows;
    EachItem(w, c, rows, [&](Obj o, const Item&) { before.insert(o); });
    bool full = false;
    for (int i = 0; i < number && !full; i++) {
        Call a(c, "AddItemByClass");
        a.in("ItemClass", k->second.o).in("ForceAdd", false).run();
        if (!a.ok) {
            err = a.err;
            return false;
        }
        if (a.outBool("Success"))
            done++;
        else
            full = true;
    }
    rows.clear();
    EachItem(w, c, rows, [&](Obj o, const Item& r) {
        if (r.id == id && !before.count(o))
            SetCondition(o, percent / 100.0);
    });
    if (full)
        err = "There is no more space";
    return !full;
}

bool ReadCatalog(const World& w, std::vector<CatalogItem>& out) {
    static const char* skip[] = {"ElectricTools",        "RepairMachine", "PhotoStudioUpgrade", "AutomationRobot",
                                 "StorageUpgrade",       "TowTruck",      "VehicleTrophy",      "BarnFinds",
                                 "CustomWallpaperFrame", "Fusepack",      "Cigarettes",         "Candy"};
    Obj table = nullptr, st = nullptr;
    std::map<Obj, Obj> defaults;  // class -> its default object
    for (int i = 0, n = NumObjs(); i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it))
            continue;
        Obj o = *(Obj*)it;
        if (!ClassOf(o))
            continue;
        if (at<uint32_t>(o, O_FLAGS) & 0x10) {
            if (IsAName(o, "BP_ProductDataBase_C"))
                defaults[ClassOf(o)] = o;
        } else if (NameIs(NameOf(o), "DT_Items") && IsAName(o, "DataTable"))
            table = o;
    }
    Obj rs = table ? FindProp(ClassOf(table), "RowStruct") : nullptr;
    if (!rs || !Get(table, "RowStruct", st) || !st) {
        Log("items: table not found");
        return false;
    }
    Obj cp = FindProp(st, "ProductClass", true), dp = FindProp(st, "DLCType", true);
    uint8_t* map = table + PropOff(rs) + 8;  // RowMap: TMap<FName, uint8*>, right after RowStruct
    FArray& d = *(FArray*)map;
    const int stride = 24;
    uint32_t* more = *(uint32_t**)(map + 0x20);
    int bits = *(int32_t*)(map + 0x28);
    if (!cp || !dp || PropSize(cp) != 8 || !d.data || d.num < 1 || d.num > 5000 || bits < d.num ||
        !Readable(d.data, (size_t)d.num * stride)) {
        Log("items: table not readable");
        return false;
    }
    std::map<int, bool> dlc;
    std::map<std::wstring, int> names;
    g_itemClass.clear();
    for (int i = 0; i < d.num; i++) {
        if (!((more ? more : (uint32_t*)(map + 0x10))[i >> 5] >> (i& 31) & 1))
            continue;
        uint8_t* e = (uint8_t*)d.data + (size_t)i * stride;
        uint8_t* row = *(uint8_t**)(e + 8);
        if (!Readable(row, PropOff(cp) + 8) || !Readable(row, PropOff(dp) + 1))
            continue;
        CatalogItem c;
        c.id = NameStr(*(FName*)e);
        Obj cls = *(Obj*)(row + PropOff(cp));
        auto def = defaults.find(cls);
        if (def == defaults.end())
            continue;
        if (std::any_of(std::begin(skip), std::end(skip),
                        [&](const char* s) { return !strncmp(c.id.c_str(), s, strlen(s)) && c.id != "CandyOne"; }))
            continue;
        int need = row[PropOff(dp)];
        if (!dlc.count(need))
            dlc[need] = HasDlc(w, (uint8_t)need);
        if (!dlc[need])
            continue;  // the game would drop it when loading
        c.name = ItemName(w, def->second);
        if (c.name.empty())
            c.name = W(c.id.c_str());
        c.kind = ItemKind(def->second);
        names[c.name]++;
        g_itemClass[c.id].set(cls);
        out.push_back(c);
    }
    for (auto& c : out)
        if (names[c.name] > 1)
            c.name += L" (" + W(c.id.c_str()) + L")";
    Log("items: %d in the catalog", (int)out.size());
    return !out.empty();
}

}  // namespace game
