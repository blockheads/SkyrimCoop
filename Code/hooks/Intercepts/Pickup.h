#pragma once
#include <cstdint>

struct TESObjectREFR;
struct PlayerCharacter;
namespace Hooks
{
using OnPickup = bool (*)(const TESObjectREFR*, int32_t);
using AfterActivate = bool (*)(bool aBefore, bool aAfter, bool aPending);
using OnGrabbed = void (*)(const TESObjectREFR*);
void SetPickupCallbacks(OnPickup aCallback, AfterActivate aAfter, OnGrabbed aGrabbed);
void WatchGrabs(bool aOn);
void GrantedPickup(PlayerCharacter& aPlayer, TESObjectREFR& aObject, int32_t aCount);
} // namespace Hooks
