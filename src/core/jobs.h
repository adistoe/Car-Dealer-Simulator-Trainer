// Starts, runs and finishes jobs.
#pragma once
#include <string>

#include "core/job_state.h"
#include "game/types.h"

enum Target { TICKED, ALL, CURRENT };

extern std::wstring g_shot;  // vehicle being photographed

void ReleaseVehicle(const std::wstring& id, bool untick = false);

// Takes a vehicle out of all jobs, except for what is being done with it right now
void DropFromJobs(const std::wstring& id);

std::wstring JobName(const Job& j);
std::wstring JobCars(const Job& j);
void NextJob();
void StartRepair();
void StartTeleport();
void StartPaint();
void StartSale(int mode);
void StartQueued(const std::wstring& id);
void StartSpawn();
void Finish(const wchar_t* head);
std::wstring ResultText(const game::Result& r);
void Step();
