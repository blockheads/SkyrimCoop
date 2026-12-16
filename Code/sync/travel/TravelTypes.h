#pragma once
#include <Values/Travel.h>
#include <map>
#include <optional>
#include <vector>

namespace Coop
{
struct TravelCell
{
    int32_t x{}, y{};
    bool operator==(const TravelCell&) const = default;
};

struct Landscape
{
    uint32_t space{};
    std::vector<TravelCell> cells;
};

struct QueuedMove
{
    Destination target;
    uint32_t marker{};
    bool door{};
    bool operator==(const QueuedMove&) const = default;
};

struct GuestMove
{
    WorldId world{};
    PlayerId player{};
    ActorLife body;
    Destination target;
};

struct MoveAttempt
{
    std::optional<QueuedMove> queued;
    bool unavailable{};
};

struct TravelConditions
{
    bool combat{};
    bool enemies{};
    bool encumbered{};
    bool damage{};
    bool airborne{};
    bool allowed{true};
};

struct TravelSignal
{
    ActionId trip{};
    Destination target;
    bool fast{};
    bool leading{};
    TravelCell grid;
    bool personal{};
    bool alreadyThere{};
    bool bringHorse{}; // The follower must move its own mount after the destination resolves.

    [[nodiscard]] bool CarryMount(bool aDead, bool aSameInteraction, bool aRidden) const;
};

enum class TravelGateStep : uint8_t
{
    Wait,
    Run,
    Cancel
};

// The answer held for one queued native move, and later the report of its completion.
struct TravelPass
{
    TravelGateStep step{};
    uint64_t number{};
    ActionId trip{};
    bool following{};
    bool forced{};
    float hours{};
};

struct ReturnTrip
{
    Journey move;
    bool landed{};
};

struct Traveler
{
    ActorLife body;
    bool alive{};
    std::optional<Destination> here;
};

struct Leash
{
    enum class Phase : uint8_t
    {
        Free,
        Grace,
        Counting,
        Returning
    };
    Phase phase{};
    uint64_t since{};
};

// What the host remembers about one player's place and moves.
struct TravelMember
{
    Traveler player;
    bool joining{};
    uint64_t last{};
    std::optional<Location> sample;
    Leash leash;
    ActionId moving{}, recall{}, deed{};
    std::optional<ReturnTrip> returning;
    uint64_t since{};
};

// A fast travel waiting for every living player's own game to allow it.
struct TravelVote
{
    Journey trip;
    uint64_t since{};
    std::map<PlayerId, ActorLife> waiting;
};

struct Landing
{
    Journey journey;
    uint64_t issued{};
    std::optional<Destination> arrived;
    unsigned attempts{};
    uint64_t retry{};
    bool story{};
};
} // namespace Coop
