#pragma once
#include "Party.h"

namespace GameTest
{
// The cell SmokeWorld puts every player in, and an NPC's base (a guard).
inline constexpr uint32_t kSmoke = 0x00031D2E, kGuard = 0x0001A67C;

void PlayerCell(FakeEngine& aEngine, uint32_t aCell);
void SmokeWorld(FakeEngine& aEngine);
std::vector<uint32_t> PlayerCopies(const FakeEngine& acEngine);
uint32_t PlayerCopy(const FakeEngine& acEngine, size_t aSkip = 0);
// Frames until acEngine has one copy of aBase (failing with acStep), then that copy.
uint32_t OneCopy(Party& aParty, const FakeEngine& acEngine, uint32_t aBase, const std::string& acStep);

// A test case's fixture (SCENARIO_METHOD): the host and one guest, joined, each game loaded by Plugins.
template <void (*Plugins)(FakeEngine&) = SmokeWorld> struct PartyOfTwo
{
    Party party{1, Plugins};
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
};
} // namespace GameTest
