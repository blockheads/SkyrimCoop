#pragma once
#include <Values/Travel.h>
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
