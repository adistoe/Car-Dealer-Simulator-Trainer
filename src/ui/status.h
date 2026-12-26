// Status line and list of events.
#pragma once
#include <windows.h>

#include <string>

void Status(const std::wstring& s);
void SetCell(HWND list, int row, int column, const std::wstring& t);
void Report(const std::wstring& s);
