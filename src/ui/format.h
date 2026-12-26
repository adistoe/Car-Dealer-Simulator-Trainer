// Formats numbers and texts.
#pragma once
#include <string>

std::wstring Pct(double v);
std::wstring Num(double v);
std::wstring Signed(double v);

// Search: every word has to occur in one of the text columns.
std::wstring Lower(std::wstring s);
