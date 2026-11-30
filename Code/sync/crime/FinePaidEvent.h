#pragma once

#include <cstdint>
#include <vector>

// The party paid a hold's fine (PayFine 40659): that hold's NPCs that were fighting a party body (crime.md, The fine).
struct FinePaidEvent
{
    std::vector<uint32_t> Fighters;
};
