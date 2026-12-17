#pragma once
#include <nlohmann/json.hpp>

namespace TestHarness
{
// Journal when this game's player is first in a new cell with its 3D and no loading screen (arrived) and when
// another player's copy loses its hide bit (copy_shown), with the wall clock both games share.
void ObserveArrivals();
// The latest entries, each with its sequence number.
[[nodiscard]] nlohmann::json ArrivalJournal();
} // namespace TestHarness
