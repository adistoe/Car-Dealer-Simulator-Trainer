// Activity: what the trainer is doing, what comes next and what it waits for.
#pragma once
#include <string>
#include <vector>

enum { ACT_NOW, ACT_NEXT, ACT_PLAN, ACT_WAITING, ACT_READY };

struct Act {
    int kind;
    std::wstring id, task, car, state;
};

extern std::vector<Act> g_acts;

void ActWidths(int w, int log);
void ShowActButtons();
void ShowActivity();
void DropWaiting();
void FirstWaiting();
