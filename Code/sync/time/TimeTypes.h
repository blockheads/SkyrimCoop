#pragma once
#include <Values/Rest.h>
#include <Values/Weather.h>
#include <array>
#include <map>
#include <optional>
#include <string_view>

namespace Coop
{
struct WeatherPreset
{
    std::string_view name;
    uint32_t form;
};
inline constexpr std::array<WeatherPreset, 6> kWeatherPresets{{{"clear", 0x81a},
                                                               {"rain", 0xc821f},
                                                               {"snow", 0x4d7fb},
                                                               {"storm", 0xc8220},
                                                               {"blizzard", 0xc8221},
                                                               {"fog", 0xc821e}}};

struct SkyView
{
    uint32_t region{};
    uint32_t shown{};
    uint32_t overrideWeather{};
    uint32_t set{};
};

struct LocalTime
{
    std::optional<TimeModel> calendar;
    SkyView sky;
    float rate{1.f};
    bool combat{};
};

struct ClockMember
{
    float rate{1.f};
    bool combat{};
    float sentRate{1.f};
    std::optional<uint32_t> region;
    uint32_t sentWeather{};
    uint64_t choice{};
    uint64_t trip{};
    bool ready{};
};
using ClockParty = std::map<PlayerId, ClockMember>;

struct ClockAnchor
{
    TimeModel calendar;
    uint64_t at{};
    float rate{1.f};
};

struct RestCounter
{
    uint32_t remaining{};
    bool manual{}; // No host movie to call the native wait step.
};

struct RestChoice
{
    uint32_t hours{};
    bool sleep{};
};

enum class ItemWindow : uint8_t
{
    Container,
    Barter
};

struct MenuTarget
{
    uint32_t handle{};
    bool gone{};
    bool dead{};
    float distance{};
};

struct MenuWatch
{
    MenuTarget opened;
    float closest{};
};
} // namespace Coop
