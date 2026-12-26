// Is the game running, and is a save loaded? Until then, everything that needs the game is disabled.
#pragma once
#include <optional>

enum class Link { NO_GAME, NO_SAVE, READY };

bool HasGame();  // false: the window runs in CDSTrainer.exe and waits for the game
bool Ready();
void SetLink(Link link);
void WaitForSave();                  // checks for a loaded save and continues once it is there
std::optional<bool> SaveIsLoaded();  // asks the game; empty if it does not answer
void ShowWaiting();                  // the status text while waiting
