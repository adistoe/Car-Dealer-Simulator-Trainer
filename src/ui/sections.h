// Titles and summaries of the sections.
#pragma once
#include <string>

inline const wchar_t* const SECTIONS[8] = {L"Edit vehicles",         L"Trading and balance",    L"Contracts and offers",
                                           L"Player and extras",     L"Put up for sale",        L"Spawn a vehicle",
                                           L"Inventory and storage", L"Activity and sale queue"};

std::wstring SectionSummary(int k);
std::wstring ScopeText(int i);
