#pragma once
#include <Functions/Actor.h>
#include <cstdint>

namespace Hooks
{
struct TravelCallbacks
{
    uintptr_t (*process)(PlayerCharacter*, Engine::SignatureOf<40438>*);
    void (*permission)(bool aQuery, bool aAllowed);
};

void SetTravelCallbacks(TravelCallbacks aCallbacks);
} // namespace Hooks
