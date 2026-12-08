#pragma once

// World: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

struct Sky;
struct TESRegion;
struct TESWeather;

ENGINE_SIGNATURE(13878, Sky*()); // Sky::GetSingleton
ENGINE_SIGNATURE(16448, void(TESRegion*, TESWeather*)); // TESRegion::SetCurrentWeather
ENGINE_SIGNATURE(16450, bool(const TESRegion*, const TESWeather*)); // TESRegion__HasWeather
ENGINE_SIGNATURE(26231, void(Sky*)); // Sky::UpdateWeather
ENGINE_SIGNATURE(26241, void(Sky*, TESWeather* apWeather, bool abOverride, bool abAccelerate)); // Sky::SetWeather
ENGINE_SIGNATURE(26243, void(Sky*, TESWeather* apWeather, bool abOverride)); // Sky::ForceWeather
ENGINE_SIGNATURE(26244, void(Sky*)); // Sky::ReleaseWeatherOverride
