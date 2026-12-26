#include "core/spawn_job.h"

#include <windows.h>
#include <commctrl.h>

#include <string>

#include "core/app.h"
#include "core/job_state.h"
#include "core/jobs.h"
#include "game/area_loading.h"
#include "game/spawn.h"
#include "game/types.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/status.h"
#include "ui/vehicle_table.h"

void SpawnStep() {
    std::wstring name = std::wstring(game::MODELS[g_spawn.model].brand) + L" " + game::MODELS[g_spawn.model].name;
    std::string err;
    auto done = [](const std::wstring& text) {
        g_spawn.id.clear();
        Finish(L"Finished");
        Report(text);
    };
    auto failed = [&](const std::string& e) { done(T(L"{0} was not created: ", {name}) + T(game::W(e))); };
    if (g_spawn.phase == 1 && !g_run.areaReady) {
        game::AreaState st = game::AREA_FAILED;
        int zone = g_spawn.zone;
        if (!RunOnMain([&] { st = game::PrepareArea(zone, err); })) {
            failed("The game is not responding");
            return;
        }
        if (st == game::AREA_WAIT) {
            Status(T(L"Loading the destination \u2026"));
            SetTimer(g_window.main, TM_STEP, 250, nullptr);
            return;
        }
        if (st == game::AREA_FAILED) {
            failed(err);
            return;
        }
        g_run.areaReady = true;
        SendMessageW(g_window.progress, PBM_SETPOS, 1, 0);
        Status(T(L"Creating {0} \u2026", {name}));
        SetTimer(g_window.main, TM_STEP, 10, nullptr);
        return;
    }
    if (g_spawn.phase == 1) {
        static std::wstring id;
        static std::string why;
        static bool ok;
        id.clear();
        why.clear();
        ok = false;  // the game may need longer than we wait
        int m = g_spawn.model, c = g_spawn.color, z = g_spawn.zone;
        if (!RunOnMain([m, c, z] { ok = game::Spawn(m, c, z, id, why); }, 60000)) {
            failed("The game is not responding");
            return;
        }
        if (!ok) {
            failed(why);
            return;
        }
        g_spawn.id = id;
        g_spawn.phase = 2;
        SendMessageW(g_window.progress, PBM_SETPOS, 2, 0);
        SetTimer(g_window.main, TM_STEP, 4000, nullptr);
        return;  // until the game has set up the paint
    }
    game::Result r;
    std::wstring id = g_spawn.id;
    if (!RunOnMain([&] { r = game::FinishSpawn(id); })) {
        done(T(L"{0} was created, but the game is not responding right now.", {name}));
        return;
    }
    bool ok = r.kind == game::Result::DONE || r.kind == game::Result::UNCHANGED;
    if (ok)
        done(T(L"{0} is ready: {1}.", {name, ZoneName(g_spawn.zone)}));
    else
        done(T(L"{0} was created, but not finished: ", {name}) +
             T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
}
