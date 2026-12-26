// Settings, stored in CDSTrainer.ini.
#pragma once
#include <string>

// They are stored in the user's AppData folder, so that the trainer folder can be moved or replaced. Up to 0.26.0 the
// file was called CDTrainer.ini, and up to 0.20.0 it was next to the trainer; it is moved over once. If AppData cannot
// be used, the settings stay in the trainer folder.
void FindSettings(const wchar_t* trainerDir);

int IniInt(const wchar_t* key, int def);
void IniSet(const wchar_t* key, const std::wstring& v);
std::wstring IniStr(const wchar_t* key);
void SaveSettings();
