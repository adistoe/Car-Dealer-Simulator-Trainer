// Balance, contracts, sales and safes.
#pragma once
#include <windows.h>

#include <vector>

#include "game/contracts.h"
#include "game/poll.h"
#include "game/safes.h"

inline const double FACTORS[] = {1, 1.5, 2, 3, 5, 10, 0};  // negotiation range, see game/negotiation.h

inline const wchar_t* const DEAL_NAMES[game::DEALS] = {L"Dealer contract", L"B2B contract", L"Car fleet",
                                                       L"Junkyard fleet", L"Pawn shop requests"};

struct Trading {
    int times[5] = {1, 1, 1, 1, 1};  // reputation, walking speed, jump height, customers, tow transporter in use
    double balance = -1;
    std::vector<game::TimedOffer> deals;
    int sellMinimum = 90;  // percent of the vehicle value
};

extern Trading g_trading;

int Times(HWND h);
void ShowBalance();
void ChangeBalance();
void ShowDeals();
void ChangeDeal(int k, int what);

// An empty field keeps the last value
int SellMinimum();

void ShowSales(const game::PollOut& r);
void ShowSafes(const game::SafeOut& s);
