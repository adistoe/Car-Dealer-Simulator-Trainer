#include "ui/theme.h"

#include <windows.h>

HFONT g_font;
int g_dpi = 96;

int S(int v) {
    return MulDiv(v, g_dpi, 96);
}

HBRUSH g_bgBrush, g_cardBrush;
HFONT g_fontBold, g_fontSec, g_fontTitle;
