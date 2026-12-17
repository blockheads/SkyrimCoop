#pragma once
#include <Functions/Actor.h>
#include <cstddef>
#include <cstdint>

namespace Hooks
{
enum class TravelStep : uint8_t
{
    Skip,
    Run,
    Track,
};

struct TravelScope
{
    alignas(void*) std::byte bytes[128]{};
};

struct TravelCallbacks
{
    TravelStep (*before)(PlayerCharacter*, TravelScope&);
    void (*after)(uintptr_t aMoved, TravelScope&);
    void (*permission)(bool aQuery, bool aAllowed);
};

void SetTravelCallbacks(TravelCallbacks aCallbacks);
} // namespace Hooks
