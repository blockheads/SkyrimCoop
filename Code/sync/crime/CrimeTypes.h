#pragma once
#include <Values/Justice.h>
#include <holders/HolderTypes.h>

namespace Coop
{
// A warning names the thief and one owner. A confiscation at sentencing covers all guests.
// Skyrim itself transfers the host's items in the latter case, before removing the rest for jail.
struct Confiscation
{
    ActorLife thief;
    ItemId owner{};
    HolderTarget destination;
};

// The engine applies the bounty locally. The host also knows how many positive skills
// it would clear, even when its own character has fewer remaining.
struct JailSentence
{
    int32_t bounty{};
    uint32_t losses{};
};

struct LockRoll
{
    uint32_t lock{}, opening{};
    bool caught{};
};

struct FinePaid
{
    uint32_t gold{};
    std::vector<ActorLife> fighters;
};

struct Theft
{
    ActorLife player;
    SubjectId object{};
    Quantity stack;
    std::optional<HolderTarget> container;
};

// A 37422 target and the item's owning base or faction. A local form is only
// meaningful during the call which looked it up. It never travels on the wire.
struct TheftTarget
{
    uint32_t form{};
    ItemId owner{};
    bool operator==(const TheftTarget&) const = default;
};

enum class Accusation : uint8_t
{
    Native,
    Ignore,
    Party
};

enum class WarningTarget : uint8_t
{
    Original,
    Thief,
    Departed
};

enum class WitnessDecision : uint8_t
{
    Native,
    Drop,
    Seen
};

struct PendingWitness
{
    WitnessDecision decision{};
    ActorLife awaiting; // 37757 must find the first state of this life before dropping the crime.
};
} // namespace Coop
