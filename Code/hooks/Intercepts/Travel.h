#pragma once
#include <Functions/Actor.h>

namespace Hooks
{
using TravelCallback = uintptr_t(PlayerCharacter*, Engine::SignatureOf<40438>*);
using TravelPermission = void(bool aQuery, bool aAllowed);
void SetTravelCallbacks(TravelCallback* apCallback, TravelPermission* apPermission);
} // namespace Hooks
