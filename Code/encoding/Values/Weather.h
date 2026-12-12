#pragma once
#include <Values/Identity.h>

namespace Coop
{
enum class WeatherAction : uint8_t
{
    Set,
    Force,
    Release
};

// The native operation requested by a player's script, before Skyrim queues a force.
struct WeatherSpell
{
    ActorLife caster;
    uint32_t weather{};
    WeatherAction action{};
    bool overrideWeather{}, accelerate{};
    template <class T> void Fields(T& a) noexcept
    {
        a(caster, weather, action, overrideWeather, accelerate);
    }
    bool operator==(const WeatherSpell&) const = default;
};
} // namespace Coop
