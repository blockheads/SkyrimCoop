#include "Combat/CombatController.h"
#include <Combat/CombatManager.h>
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

CombatManager* CombatManager::Get() noexcept
{
    POINTER_SKYRIMSE(CombatManager*, manager, 405246);
    return *manager.Get();
}

float CombatManager::GetLowestStealthPoints(Actor* apActor) noexcept
{
    ENGINE_FUNCTION(lowest, 46877);
    return lowest(this, apActor);
}
