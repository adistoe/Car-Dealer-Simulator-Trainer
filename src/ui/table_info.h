// Legend of the vehicle table and free spaces.
#pragma once
#include <windows.h>

extern int g_spacesH;

int Legend(HDC dc, int w, bool draw);
int Spaces(HDC dc, int w, bool draw);
void ShowSpaces();
