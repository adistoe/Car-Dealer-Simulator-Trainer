#include <windows.h>

#include <vector>

#include "check.h"
#include "core/sale_queue.h"
#include "core/settings.h"
#include "temp_ini.h"

static game::Car CarWith(const wchar_t* id, game::Lock lock) {
    game::Car c;
    c.id = id;
    c.lock = lock;
    return c;
}

TEST(queue, survives_restart) {
    TempIni ini;
    game::SaleOptions opt;
    opt.range = game::PRICE_OWN;
    opt.own = 12500;
    opt.fixed = true;
    opt.leasing = false;
    opt.online = true;
    opt.warranty = false;
    Enqueue(L"B2", opt, false);
    Enqueue(L"A1", game::SaleOptions{}, true);
    TempIni::Forget();
    LoadQueue();
    EQUAL(g_saleQueue.waiting.size(), 2u);
    if (g_saleQueue.waiting.size() != 2)
        return;
    const Waiting& w = g_saleQueue.waiting[0];
    EQUAL(w.id, L"B2");  // order of adding, not of the names
    EQUAL(w.opt.range, (int)game::PRICE_OWN);
    EQUAL((int)w.opt.own, 12500);
    CHECK(w.opt.fixed && !w.opt.leasing && w.opt.online && !w.opt.warranty);
    CHECK(!w.photos);
    EQUAL(g_saleQueue.waiting[1].id, L"A1");
    CHECK(g_saleQueue.waiting[1].photos);
}

TEST(queue, ignores_damaged_entries) {
    TempIni ini;
    WritePrivateProfileStringW(L"SaleQueue", L"SHORT", L"1,0,0", g_app.iniPath);
    WritePrivateProfileStringW(L"SaleQueue", L"RANGE", L"1,99,0,0,0,0,0,0", g_app.iniPath);
    WritePrivateProfileStringW(L"SaleQueue", L"GOOD", L"2,0,0,0,0,0,0,1", g_app.iniPath);
    LoadQueue();
    EQUAL(g_saleQueue.waiting.size(), 1u);
    CHECK(FindWaiting(L"GOOD"));
}

TEST(queue, adding_twice_updates) {
    TempIni ini;
    game::SaleOptions opt;
    Enqueue(L"A1", opt, true);
    opt.own = 900;
    Enqueue(L"A1", opt, false);
    EQUAL(g_saleQueue.waiting.size(), 1u);
    EQUAL((int)g_saleQueue.waiting[0].opt.own, 900);
    CHECK(!g_saleQueue.waiting[0].photos);
}

TEST(queue, removing) {
    TempIni ini;
    Enqueue(L"A1", {}, true);
    Enqueue(L"B2", {}, true);
    Unqueue(L"A1");
    Unqueue(L"UNKNOWN");
    CHECK(!FindWaiting(L"A1"));
    TempIni::Forget();
    LoadQueue();
    EQUAL(g_saleQueue.waiting.size(), 1u);
}

TEST(queue, marks_vehicles) {
    TempIni ini;
    SetOwn(L"MINE", true);
    Enqueue(L"OTHER SAVE", {}, true);
    Enqueue(L"A1", {}, true);
    Enqueue(L"SOLD", {}, true);
    std::vector<game::Car> cars{CarWith(L"A1", game::L_FREE), CarWith(L"SOLD", game::L_FOR_SALE),
                                CarWith(L"MINE", game::L_FREE), CarWith(L"LEFT", game::L_WAITING)};
    MarkOwn(cars);
    EQUAL((int)cars[0].lock, (int)game::L_WAITING);
    EQUAL((int)cars[1].lock, (int)game::L_FOR_SALE);
    EQUAL((int)cars[2].lock, (int)game::L_BY_USER);
    EQUAL((int)cars[3].lock, (int)game::L_FREE);
    EQUAL(g_saleQueue.places.size(), 2u);  // vehicles of another save do not count
    EQUAL(g_saleQueue.places[L"A1"], 1);
}

TEST(queue, new_queue_resumes) {
    TempIni ini;
    SetPaused(true);
    EQUAL(IniInt(L"SaleQueuePaused", 0), 1);
    Enqueue(L"A1", {}, true);
    CHECK(!g_saleQueue.paused);
    EQUAL(IniInt(L"SaleQueuePaused", 1), 0);
}

TEST(queue, postponing) {
    TempIni ini;
    Enqueue(L"A1", {}, true);
    Postpone(L"A1", L"no space");
    DWORD first = FindWaiting(L"A1")->retry - GetTickCount();
    CHECK(first > 50000 && first <= 60001);
    for (int i = 0; i < 20; i++)
        Postpone(L"A1", L"no space");
    DWORD last = FindWaiting(L"A1")->retry - GetTickCount();
    CHECK(last > 590000 && last <= 600001);  // ten minutes at most
    EQUAL(FindWaiting(L"A1")->why, L"no space");
    SetPaused(false);
    EQUAL(FindWaiting(L"A1")->retry, 0u);
}
