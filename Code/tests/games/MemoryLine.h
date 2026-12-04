#pragma once

// Tier 2's network and clock (docs/design/testing.md, Test time): the games' time moves only when a test frame
// advances it, and their connections are queues in this process that deliver in that time, with the line's delay,
// jitter and loss drawn from a seed. Under COOP_NET the games run on the wall clock over enet instead (UdpRelay).
#include "UdpRelay.h"

#include <GameClock.h>
#include <Link.h>

#include <memory>

namespace GameTest
{
namespace TestTime
{
// From main, unless COOP_NET: the games' clock is the test's, their links MemoryLine's.
void Install();
// The games run on test time (Install ran).
[[nodiscard]] bool On() noexcept;
void Advance(double aMs) noexcept;
// A party's clock starts on a whole second: a case runs alike whatever ran before it.
void NewParty() noexcept;
} // namespace TestTime

// While one lives, the games' links are enet's on loopback, still in test time: Steam's tunnel carries enet's datagrams
// (steam_flows.cpp). Made before the Party, so it outlives it.
struct EnetLine
{
    EnetLine() noexcept;
    ~EnetLine();
    EnetLine(const EnetLine&) = delete;
    EnetLine& operator=(const EnetLine&) = delete;
};

namespace MemoryLine
{
// The conditions the next connection a game dials gets (Party::Join), with its own seed.
void SetNextConditions(const NetConditions& acConditions, uint32_t aSeed) noexcept;
} // namespace MemoryLine
} // namespace GameTest
