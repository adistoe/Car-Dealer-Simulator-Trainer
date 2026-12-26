#include "game/trucks.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

#include "game/negotiation.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

bool MoveItem(Obj item, Obj from, Obj to) {
    Call add(to, "AddItem");
    add.in("Item", item).in("ForceAdd", false).run();
    if (!add.ok || !add.outBool("Success"))
        return false;
    Call(from, "RemoveItem").in("Item", item).run();
    return true;
}

static void Unload(Obj truck, Obj spawner, Obj storage, TruckOut& out, ULONGLONG until) {
    for (Obj box : Objects(spawner, "ShopBoxes")) {
        Obj c = nullptr;
        if (!Alive(box) || !Get(box, "BC_ShopBoxContainer", c) || !Alive(c))
            continue;
        Call p(box, "GetAttachParentActor");
        p.run();
        if (!p.ok || p.out<Obj>("ReturnValue") != truck)
            continue;  // already taken off the truck
        for (Obj stack : Objects(c, "Items")) {
            if (!Alive(stack))
                continue;
            for (Obj item : Objects(stack, "ItemInstances")) {
                if (!Alive(item))
                    continue;
                if (!MoveItem(item, c, storage)) {
                    out.full = true;
                    break;
                }
                out.stored++;
                if (GetTickCount64() > until)
                    return;
            }
        }
        if (Objects(c, "Items").empty())
            Call(box, "K2_DestroyActor").run();
    }
}

// The employees who sell parts right now, and the condition in percent up to which they do; -1: nobody does
static int SellThreshold(std::vector<Obj>& who) {
    int best = -1;
    for (int i = 0, n = NumObjs(); i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it))
            continue;
        Obj o = *(Obj*)it;
        if (!ClassOf(o) || (at<uint32_t>(o, O_FLAGS) & 0x30) || !IsAName(o, "BP_Employer_C"))
            continue;
        bool active = true;
        Rows q(FindProp(ClassOf(o), "TaskQueue"), o);
        for (int k = 0; k < q.num; k++)
            if (Obj* task = q.field<Obj>(k, "TaskClass"), p = FindProp(q.type, "bIsActive");
                task && *task && p && NameIs(NameOf(*task), "Work_SellDamagedParts_C"))
                active = BoolGet(p, q.data + (size_t)k * q.size);
        Rows r(FindProp(ClassOf(o), "TaskSettings"), o);
        for (int k = 0; active && k < r.num; k++) {
            Obj* task = r.field<Obj>(k, "Task");

            struct Inst {
                Obj type;
                uint8_t* data;
            }* v = r.field<Inst>(k, "TaskSettings");

            if (!task || !*task || !v || !v->type || !v->data || !NameIs(NameOf(*task), "Work_SellDamagedParts_C"))
                continue;
            Obj p = FindProp(v->type, "DurabilityThresholdPercent", true);
            if (p && PropSize(p) == 4) {
                best = std::max(best, *(int32_t*)(v->data + PropOff(p)));
                who.push_back(o);
            }
        }
    }
    return best;
}

// The game also sends the truck while one of them still carries a box with such parts. Without this it would come again
// and again, because the truck is gone before he gets there. Returns false if a box is left that he has to bring
// himself.
static bool LoadCarried(Obj truck, const std::vector<Obj>& who, int percent, TruckOut& out) {
    for (Obj o : who) {
        Call g(o, "GetCarriedBoxes");
        g.run();
        FArray a = g.out<FArray>("CarriedBoxes");
        if (!g.ok || !a.data || a.num < 1 || a.num > 50)
            continue;
        std::vector<Obj> boxes((Obj*)a.data, (Obj*)a.data + a.num);
        Obj hand = nullptr;
        if (!Get(o, "CarryBoxNpcAbility", hand) || !Alive(hand))
            return false;
        for (Obj box : boxes) {
            Obj c = nullptr;
            if (!Alive(box) || !Get(box, "BC_ShopBoxContainer", c) || !Alive(c))
                return false;
            int n = 0;
            bool sell = true;
            double v = 0;
            for (Obj stack : Objects(c, "Items"))
                if (Alive(stack))
                    for (Obj item : Objects(stack, "ItemInstances"))
                        if (Alive(item)) {
                            n++;
                            sell = sell && IsAName(item, "BP_Product_CarPartBase_C") && Get(item, "Durability", v) &&
                                   v <= percent / 100.0 + 1e-6;
                        }
            if (!sell || !n)
                return false;  // something else, for example a delivery for the storage
            Call full(truck, "IsDepositFull");
            full.run();
            if (!full.ok)
                return false;
            if (full.outBool("bFull"))
                return true;
            Call r(hand, "RemoveBoxFromHand");
            r.in("BoxActor", box).in("bPlayDropSound", false).run();
            if (!r.ok || !r.outBool("ReturnValue"))
                return false;
            Call d(truck, "DepositBox");
            d.in("ShopBox", box).run();
            if (!d.ok || !d.outBool("bSuccess"))
                return false;
            out.sold += n;
        }
    }
    return true;
}

static bool Load(const World& w, Obj truck, Obj storage, TruckOut& out) {
    std::vector<Obj> who;
    int percent = SellThreshold(who);
    Obj cls = FindClass("BP_NPCBOX_C");
    if (!cls)
        cls = FindClass("BP_ShopBox_C");
    FTransform at_;
    FVector pos;
    if (percent < 0 || !cls || !w.gameplay || !Location(truck, pos)) {
        Log("truck: %s", percent < 0 ? "no employee sells parts right now" : "loading is not possible");
        return false;
    }
    at_.x = pos.x;
    at_.y = pos.y;
    at_.z = pos.z + 100;
    for (int n = 0; n < 50; n++) {
        Call full(truck, "IsDepositFull");
        full.run();
        if (!full.ok)
            return false;
        if (full.outBool("bFull"))
            return true;
        Call g(storage, "Get Items");
        g.in("Durability", percent / 100.0).in("Operator", (uint8_t)4);  // 4: less or equal
        for (const char* p :
             {"CheckOnlyCarParts", "IncludeItemsWith_NoTag", "IncludeItemsWith_StandardTag",
              "IncludeItemsWith_SportTag", "IncludeItemsWith_RaceTag", "OnlySellableItems", "bExcludeLockedItems"})
            g.in(p, true);
        g.run();
        FArray items = g.out<FArray>("Items");
        if (!g.ok) {
            Log("truck: %s", g.err.c_str());
            return false;
        }
        if (!items.data || items.num < 1)
            return LoadCarried(truck, who, percent, out);
        Call b(w.gameplay, "BeginDeferredActorSpawnFromClass");
        b.in("WorldContextObject", w.gameMode)
            .in("ActorClass", cls)
            .in("SpawnTransform", at_)
            .in("CollisionHandlingOverride", (uint8_t)1)
            .run();
        Obj box = b.out<Obj>("ReturnValue"), c = nullptr;
        if (!b.ok || !box) {
            Log("truck: no box %s", b.err.c_str());
            return false;
        }
        SetBool(box, "FInishSetup", true);
        Call f(w.gameplay, "FinishSpawningActor");
        f.in("Actor", box).in("SpawnTransform", at_).run();
        int moved = 0;
        if (f.ok && Get(box, "BC_ShopBoxContainer", c) && Alive(c))
            for (int i = 0; i < items.num && i < 10; i++)
                moved += MoveItem(((Obj*)items.data)[i], storage, c);
        if (!moved) {
            Call(box, "K2_DestroyActor").run();
            return false;
        }
        Call(box, "AddItemToSaveSystem").run();
        Call d(truck, "DepositBox");
        d.in("ShopBox", box).run();
        if (!d.ok || !d.outBool("bSuccess")) {
            Log("truck: box not loaded %s", d.err.c_str());
            return false;
        }
        out.sold += moved;
    }
    return true;
}

void TruckTick(const World& w, TruckOut& out) {
    static std::map<Obj, ULONGLONG> skip;
    static ULONGLONG pause;
    Obj storage = nullptr;
    if (!g_track.delivery.alive()) {
        g_track.step(2000);
        return;
    }
    if (GetTickCount64() < pause || !Get(w.gameMode, "BPC_PlayerStorage", storage) || !Alive(storage))
        return;
    for (Obj t : Objects(g_track.delivery.o, "ActiveTrucks")) {
        bool unpack = false, pack = false, done = true;
        Obj boxes = nullptr, spawner = nullptr;
        if (!Alive(t) || !GetBool(t, "IsWaitingForUnpack", unpack) || !GetBool(t, "IsWaitingForPack", pack) ||
            !GetBool(t, "IsPackingFinished", done))
            continue;
        if (unpack && Get(t, "Boxes", boxes) && Alive(boxes) && Get(boxes, "ChildActor", spawner) && Alive(spawner)) {
            Unload(t, spawner, storage, out, GetTickCount64() + 15);
            if (out.full)
                pause = GetTickCount64() + 5000;  // try again later, maybe there is room by then
            if (out.stored)
                Log("truck: %d items stored%s", out.stored, out.full ? ", storage full" : "");
        }
        if (pack && !done && !(skip.count(t) && GetTickCount64() < skip[t])) {
            if (Load(w, t, storage, out))
                SetBool(t, "IsPackingFinished", true);
            else
                skip[t] = GetTickCount64() + 60000;  // the employee does it as usual
            Log("truck: %d parts loaded for sale", out.sold);
        }
    }
}

}  // namespace game
