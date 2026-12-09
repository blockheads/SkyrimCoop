#include "Sky/Sky.h"
#include <TES.h>
#include <VersionDb.h>
#include <Functions/References.h>
#include <Functions/World.h>


namespace
{
// The player's weather region, picked on each cell event (PlayerRegionState::Handle 41264).
struct PlayerRegionState
{
    uint8_t unk0[0x48];
    TESRegion* pLastKnownWeatherRegion; // 48
};
static_assert(offsetof(PlayerRegionState, pLastKnownWeatherRegion) == 0x48);
} // namespace

Sky* Sky::Get() noexcept
{
    ENGINE_FUNCTION(skyGet, 13878);

    return skyGet.Get()();
}

void Sky::ReleaseWeatherOverride() noexcept
{
    ENGINE_FUNCTION(releaseWeatherOverride, 26244);

    releaseWeatherOverride(this);
}

TESWeather* Sky::GetWeather() const noexcept
{
    return pCurrentWeather;
}

TESRegion* Sky::PlayerWeatherRegion() noexcept
{
    // An interior without a sky region falls back to the player's, as 26231 does.
    if (const TES* pTes = TES::Get(); pTes && pTes->interiorCell)
    {
        ENGINE_FUNCTION(getSkyRegion, 19007);
        if (TESRegion* pRegion = getSkyRegion(pTes->interiorCell))
            return pRegion;
    }
    POINTER_SKYRIMSE(PlayerRegionState*, regionState, 400477);
    const PlayerRegionState* pState = *regionState.Get();
    return pState ? pState->pLastKnownWeatherRegion : nullptr;
}

bool TESRegion::HasWeather(const TESWeather* apWeather) const noexcept
{
    ENGINE_FUNCTION(hasWeather, 16450);
    return hasWeather(this, apWeather);
}

void TESRegion::SetCurrentWeather(TESWeather* apShown) noexcept
{
    ENGINE_FUNCTION(setCurrentWeather, 16448);
    setCurrentWeather(this, apShown);
}
