#include "ui/format.h"

#include <windows.h>

#include <cmath>
#include <string>

std::wstring Pct(double v) {
    return std::to_wstring((int)std::floor(v * 100 + 0.0001)) + L" %";
}

std::wstring Num(double v) {  // 1234567 -> 1'234'567
    std::wstring s = std::to_wstring((long long)std::llround(std::fabs(v)));
    for (int i = (int)s.size() - 3; i > 0; i -= 3)
        s.insert(i, L"'");
    return (std::llround(v) < 0 ? L"-" : L"") + s;
}

std::wstring Signed(double v) {
    return (std::llround(v) > 0 ? L"+" : L"") + Num(v);
}

std::wstring Lower(std::wstring s) {
    CharLowerBuffW(s.data(), (DWORD)s.size());
    return s;
}
