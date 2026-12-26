// Colors, fonts and sizes.
#pragma once
#include <windows.h>

inline constexpr COLORREF C_BG = RGB(243, 244, 246), C_CARD = RGB(255, 255, 255), C_LINE = RGB(223, 226, 231),
                          C_TEXT = RGB(31, 35, 40), C_MUTED = RGB(98, 106, 116), C_ACCENT = RGB(0, 103, 192),
                          C_ACCENT_DOWN = RGB(0, 78, 148), C_ACCENT_HOT = RGB(26, 124, 212), C_HOT = RGB(236, 243, 251),
                          C_DOWN = RGB(217, 230, 244), C_ROW = RGB(248, 249, 251), C_SALE = RGB(38, 98, 150),
                          C_NEW = RGB(20, 125, 60), C_OWN = RGB(165, 95, 0), C_LOCKED = RGB(150, 155, 162),
                          C_WAIT = RGB(112, 80, 190),  // vehicles in the table
    C_FULL = RGB(190, 40, 40);

// Look: Windows 11 colors; sizes in pixels at 100 % display scaling, see S()
struct Theme {
    int dpi = 96;
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSection = nullptr;
    HFONT fontTitle = nullptr;
    HBRUSH background = nullptr;
    HBRUSH card = nullptr;
};

extern Theme g_theme;

int S(int v);
