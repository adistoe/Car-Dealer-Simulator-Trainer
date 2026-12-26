#include "check.h"
#include "core/settings.h"
#include "temp_ini.h"

TEST(settings, defaults) {
    TempIni ini;
    EQUAL(IniInt(L"Missing", 42), 42);
    EQUAL(IniStr(L"Missing"), L"");
}

TEST(settings, values) {
    TempIni ini;
    IniSet(L"Number", L"17");
    IniSet(L"Text", L"red suv");
    EQUAL(IniInt(L"Number", 0), 17);
    EQUAL(IniStr(L"Text"), L"red suv");
    IniSet(L"Number", L"18");
    EQUAL(IniInt(L"Number", 0), 18);
}

TEST(settings, locked_vehicles) {
    TempIni ini;
    SetOwn(L"A1", true);
    SetOwn(L"B2", true);
    SetOwn(L"A1", false);
    TempIni::Forget();
    LoadOwn();
    EQUAL(g_own.size(), 1u);
    CHECK(g_own.count(L"B2"));
}

TEST(settings, pending_repairs) {
    TempIni ini;
    SetPending(L"A1", 3);
    SetPending(L"B2", 1);
    SetPending(L"B2", 0);
    TempIni::Forget();
    LoadPending();
    EQUAL(g_pending.size(), 1u);
    CHECK(g_pending.count(L"A1"));
}
