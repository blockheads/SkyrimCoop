#pragma once

#include <Messages/CharacterMessages.h>

namespace KillMoveRules
{
// A player character may always be in a kill move; an NPC must be able to pair (alive, graph running: CanPair).
struct Participant
{
    bool IsPlayer{};
    bool CanPair{};
};

constexpr uint8_t Judge(Participant aStarter, Participant aPartner) noexcept
{
    const auto cAllowed = [](Participant aActor) { return aActor.IsPlayer || aActor.CanPair; };
    return cAllowed(aStarter) && cAllowed(aPartner) ? Payloads::Lock::kNone : Payloads::Lock::kNotAllowed;
}
} // namespace KillMoveRules
