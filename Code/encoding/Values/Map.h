#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <optional>
#include <vector>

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

// One live update or a page of sites touched since the transferred world opened.
// A clear has changesPin set and no point. A discovery alone leaves the pin alone.
struct MapPage
{
    static constexpr unsigned kPlaces = 128;
    bool changesPin{};
    std::optional<MapPoint> pin;
    std::vector<Discovery> places;
    template <class T> void Fields(T& a) noexcept
    {
        a(changesPin, pin, Wire::List(places, kPlaces));
    }
    bool operator==(const MapPage&) const = default;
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
