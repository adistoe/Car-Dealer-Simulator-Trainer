// What the buttons, lists and fields of the window do.
#pragma once
#include <windows.h>

// event: notification code of the control. Returns false if the command was ignored.
bool OnCommand(int id, int event, HWND control);
