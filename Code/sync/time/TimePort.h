#pragma once
#include <time/TimeTypes.h>

namespace Coop
{
// Main thread, between frames. No borrowed menu, form or actor survives a call.
struct TimePort
{
    virtual ~TimePort() = default;
    virtual void Enable(bool aGuest) = 0;
    virtual void Release(bool aReplaced) = 0;
    [[nodiscard]] virtual LocalTime ReadTime() = 0;
    virtual void SetClock(const TimeModel& aTime) = 0;
    virtual void Advance(float aHours) = 0;
    virtual void LimitRate(float aOtherPlayers) = 0;
    [[nodiscard]] virtual uint32_t RegionWeather(uint32_t aRegion, uint32_t aShown) = 0;
    virtual void ChangeWeather(const WeatherSpell& aSpell) = 0;
    virtual void HoldWeather(uint32_t aWeather) = 0;

    virtual void OpenRest(bool aSleep) = 0;
    [[nodiscard]] virtual bool RestReady() = 0;
    [[nodiscard]] virtual bool BeginRest(RestChoice aChoice, bool aDrive) = 0;
    [[nodiscard]] virtual std::optional<RestCounter> Remaining() = 0;
    [[nodiscard]] virtual uint32_t StepRest() = 0;
    virtual void Follow(uint32_t aRemaining) = 0;
    virtual void EndRest() = 0;

    [[nodiscard]] virtual std::optional<MenuTarget> Target(ItemWindow aWindow) = 0;
    virtual void Close(ItemWindow aWindow) = 0;
};
} // namespace Coop
