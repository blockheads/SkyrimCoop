#pragma once
#include <Values/Identity.h>
#include <optional>

namespace Coop
{
// The native pick is an unquantized point on a world map.
struct MapPoint
{
    uint32_t world{};
    float x{}, y{}, z{};
    template <class T> void Fields(T& a) noexcept
    {
        a(world, x, y, z);
    }
    bool operator==(const MapPoint&) const = default;
};

struct Discovery
{
    uint32_t reference{};
    bool visible{}, fastTravel{};
    template <class T> void Fields(T& a) noexcept
    {
        a(reference, visible, fastTravel);
    }
    bool operator==(const Discovery&) const = default;
};

// One placed reference, or the single custom marker. Both absent means remove the latter.
struct MapChange
{
    std::optional<Discovery> place;
    std::optional<MapPoint> pin;
    template <class T> void Fields(T& a) noexcept
    {
        a(place, pin);
    }
    bool operator==(const MapChange&) const = default;
};

struct MapRequest
{
    ActorLife player;
    MapChange change;
    template <class T> void Fields(T& a) noexcept
    {
        a(player, change);
    }
    bool operator==(const MapRequest&) const = default;
};
} // namespace Coop
