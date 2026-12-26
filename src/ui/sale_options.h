// Options for ads, automatic selling and the showroom.
#pragma once
#include <string>

extern std::wstring g_showModel;  // preferred model, empty: any

int Haggling();
void ShowSellHint();
void FillShowModels();
void ShowChanged();
void LoadAd();
