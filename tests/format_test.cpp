#include "check.h"
#include "ui/format.h"

TEST(format, percent) {
    EQUAL(Pct(0), L"0 %");
    EQUAL(Pct(1), L"100 %");
    EQUAL(Pct(0.999), L"99 %");  // only perfect vehicles show 100
    EQUAL(Pct(0.29), L"29 %");   // 0.29 * 100 is slightly below 29
}

TEST(format, thousands) {
    EQUAL(Num(0), L"0");
    EQUAL(Num(999), L"999");
    EQUAL(Num(1000), L"1'000");
    EQUAL(Num(1234567), L"1'234'567");
    EQUAL(Num(-1234.4), L"-1'234");
    EQUAL(Num(-0.4), L"0");
}

TEST(format, sign) {
    EQUAL(Signed(1500), L"+1'500");
    EQUAL(Signed(-1500), L"-1'500");
    EQUAL(Signed(0.2), L"0");
}

TEST(format, lower) {
    EQUAL(Lower(L""), L"");
    EQUAL(Lower(L"SUV \u00C4\u00D6\u00DC"), L"suv \u00E4\u00F6\u00FC");
}
