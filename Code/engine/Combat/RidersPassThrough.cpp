// Players on one horse pass through each other (HitRules::RideTogether, docs/re/systems/player-mount.md): a swing's
// pick and sweep, and a projectile's hits, skip the other rider as the engine skips the rider's own mount.
#include <Actor.h>
#include <Combat/HitOwnership.h>
#include <Havok/SwingCast.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <PlayerHands.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Havok.h>

namespace
{
// Actor::IsInAttackCone (47297): is aTarget, any reference (not only an actor), within the attack's hit cone.
Hooks::TrampolineOf<47297> RealInAttackCone;

bool HookInAttackCone(Actor* apAttacker, TESObjectREFR* apTarget, const float* apFrom, const float* apTo, void* apAttackData, float aConeMult,
                      float* apAngle, bool aIgnoreAngleOffset)
{
    if (HitRules::RideTogether(Cast<Actor>(apTarget), apAttacker))
        return false;
    return RealInAttackCone(apAttacker, apTarget, apFrom, apTo, apAttackData, aConeMult, apAngle, aIgnoreAngleOffset);
}

// hkpAllCdPointCollector's linear cast (25931), called only by the swing's sweep (38628): its hits on the swinger's
// fellow rider are taken out, so the sweep takes the next body behind it.
Hooks::TrampolineOf<25931> RealSwingCast;

bool HookSwingCast(void* apCollector, void* apWorld, const float* apFrom, const float* apDirection, float aLength)
{
    const bool cHit = RealSwingCast(apCollector, apWorld, apFrom, apDirection, aLength);
    Actor* pSwinger = PlayerHands::Swinger();
    if (!cHit || !pSwinger)
        return cHit;
    return HitRules::DropFellowRiderHits(apCollector, *pSwinger) > 0;
}

// DealDamage 38627: one weapon hit on its chosen target, dropped between the riders.
struct RideTogether : Hooks::Before<38627>
{
    static bool Hook(Actor* apAttacker, Actor* apTarget, void*, bool)
    {
        if (!HitRules::RideTogether(apTarget, apAttacker))
            return false;
        spdlog::debug("{:X}'s blow on {:X} dropped: they ride together", apAttacker->formID, apTarget->formID);
        return true;
    }
};

Hooks::Initializer s_ridersPassThroughHooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(47297, RealInAttackCone, HookInAttackCone);
    HOOK_ID(25931, RealSwingCast, HookSwingCast);
    Hooks::Install<RideTogether>();
});
} // namespace
