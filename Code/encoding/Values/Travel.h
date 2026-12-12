#pragma once
#include <Values/ActorMotion.h>

namespace Coop
{
// Queued exterior destinations often have only a worldspace and coordinates.
// A local cell number is never needed to resolve them on a different game.
struct Destination
{
    uint32_t space{};
    Location place;
    template <class T> void Fields(T& a) noexcept
    {
        a(space, place);
    }
    bool operator==(const Destination&) const = default;
};

enum class TravelEvent : uint8_t
{
    Here, // First observation, or a personal move.
    Depart,
    Door,
    Fast,
    Gather,
    Forced, // A move built inside 40438, such as release from jail.
    Checked,
    Denied, // Skyrim rejected a map selection before a move was queued.
    Arrived,
    LeashOn,
    LeashOff,
    ToggleLeash,
    Story,      // The host's own queued MoveTo, including one in the current room.
    Unreachable // A follower could not resolve the destination of a scripted move.
};

enum class TravelBlock : uint8_t
{
    None,
    Combat,
    Enemies,
    Weight,
    Damage,
    Air,
    Busy
};

struct TravelRequest
{
    ActorLife body;
    TravelEvent event{};
    uint64_t number{}; // Owner's queued move. Replacing a target replaces its number.
    ActionId trip{};   // Only a reply names the host's action.
    Destination target;
    TravelBlock block{};
    float hours{}; // Suppressed calendar advance on the map leader’s game.
    template <class T> void Fields(T& a) noexcept
    {
        a(body, event, number, trip, target, block, hours);
    }
    bool operator==(const TravelRequest&) const = default;
};

enum class TravelOrder : uint8_t
{
    Check,
    Refuse,
    Personal,
    Start,
    Settle,
    Recall,
    CancelRecall,
    Story,
    Deed // Ask this player to make its own native move. The normal departure decides who follows.
};

struct Journey
{
    ActionId trip{};
    PlayerId leader{};
    uint64_t number{};
    TravelOrder order{};
    Destination target;
    bool fast{};
    PlayerId blocker{};
    TravelBlock block{};
    template <class T> void Fields(T& a) noexcept
    {
        a(trip, leader, number, order, target, fast, blocker, block);
    }
    bool operator==(const Journey&) const = default;
};
} // namespace Coop
