// Places the controls.
#pragma once
#include <windows.h>

#include <vector>

// White area; head: height of its title row; lines: dividers
struct Card {
    RECT r;
    int head;
    std::vector<int> lines;
};

extern bool g_open[8];
extern int g_scope, g_scroll, g_contentH;  // which vehicles the actions use: ticked, all, current/last
extern std::vector<Card> g_cards;

void BarLayout();
void Layout();
void Scroll(int to);
