// Extras: player, fuel, reputation and money.
#pragma once
#include <string>

#include "game/types.h"

namespace game {

struct Extras {
    bool fuel = false, wash = false, accel = false;
    double speed = 1, jump = 1, reputation = 1, customers = 1;
};

bool ReadNumber(Obj o, const char* n, double& v);

// Sets a value to (value of the game) * factor; returns true if something was changed
bool Tune(Obj o, const char* prop, double factor);

void Untune(const char* prop);
FArray* WashStrength(Obj tool);
Obj Economy(const World& w);
bool SetMoney(double target, std::string& err);
void ExtrasTick(const World& w, Obj pawn, const Extras& x, double& money);
void ExtrasOff();

}  // namespace game
