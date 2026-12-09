#pragma once

struct Sky;
struct TESWeather;
struct TimeData;

// Our calls on the game's clock and weather (future hooks/time). Each lives beside the hook it passes.
namespace TimeCalls
{
// The other players' slowest multiplier: the clock runs at the slower of it and what this game's engine wants
// (BSTimer.cpp, past our SetGlobalTimeMultiplier hook 68245).
void SetSharedMultiplier(float aMultiplier) noexcept;
// Runs the clock aGameHours on as a wait does (Calendar::Update 36291, past our hook in TimeManager.cpp): date, days
// passed, Days Passed stat.
void Advance(TimeData& aTime, float aGameHours) noexcept;
// The engine's fade into it (26241, past our hook in Sky/Sky.cpp); aOverride: a forced weather the regions do not change.
void FadeTo(Sky& aSky, TESWeather* apWeather, bool aOverride) noexcept;
} // namespace TimeCalls
