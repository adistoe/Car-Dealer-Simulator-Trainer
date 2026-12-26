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

struct LayoutState {
    bool open[8] = {true, true, true, true, true, true, true, true};  // unfolded sections
    int scope = 0;  // which vehicles the actions use: ticked, all, current/last
    int scroll = 0;
    int contentHeight = 0;
    std::vector<Card> cards;
};

extern LayoutState g_layout;

void BarLayout();
void Layout();
void Scroll(int to);
