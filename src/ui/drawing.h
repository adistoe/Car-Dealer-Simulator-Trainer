// Draws cards, buttons and table headers.
#pragma once
#include <windows.h>

void PaintPanel(HWND h, HDC dc);
void DrawButton(DRAWITEMSTRUCT* d);
void Redraw(HWND h);
void RedrawHeads();

// The check box is a child of the header, so it scrolls along with the table.
LRESULT CALLBACK HeaderProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR);
