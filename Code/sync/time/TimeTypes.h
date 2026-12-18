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
    std::optional<float> processSeconds; // ProcessLists clock used by the actor's magic update.
};

struct RestActor
{
    PlayerId player{};
    ActorLife body;
    bool alive{};
    bool fighting{};
};

struct ClockMember
{
    float rate{1.f};
    ActorLife localCombat; // The life whose own clock reported combat.
    float sentRate{1.f};
    std::optional<uint32_t> region;
    uint32_t sentWeather{};
    uint64_t choice{};
    uint64_t trip{};
    bool ready{};
    std::optional<double> sheetAt; // Playing seconds at admission or report, adjusted for this player's fast travel.
};
using ClockParty = std::map<PlayerId, ClockMember>;

struct ClockAnchor
{
    TimeModel calendar;
    uint64_t at{};
    float rate{1.f};
};

// One request from Skyrim for a clock rate (68245).
struct RateAnswer
{
    float noted{1.f};   // this game's own rate, what its clock returns to
    float applied{1.f}; // what its clock runs at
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
