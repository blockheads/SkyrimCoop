#include "Combat/CombatController.h"
#include <Actor.h>
#include <TESObjectREFR.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <Functions/AI.h>

Actor* CombatController::GetAttacker() const noexcept
{
    if (handleCount)
        return pCachedAttacker.object;
    return Cast<Actor>(TESObjectREFR::GetByHandle(attackerHandle));
}

void CombatController::SetTarget(Actor* apTarget)
{
    ENGINE_FUNCTION(setTarget, 33235);
    setTarget(this, apTarget);
}


