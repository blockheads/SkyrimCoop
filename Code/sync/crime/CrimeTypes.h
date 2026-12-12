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

enum class WitnessDecision : uint8_t
{
    Native,
    Drop,
    Seen
};
} // namespace Coop
