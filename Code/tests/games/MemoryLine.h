#pragma once

// GameTests' clock and in-memory line (docs/design/testing.md, Test time): time moves only as a test frame advances
// it; connections deliver in that time with a seeded delay, jitter and loss.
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
