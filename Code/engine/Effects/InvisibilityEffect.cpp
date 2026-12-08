#include "Effects/InvisibilityEffect.h"
#include <Actor.h>
#include <ActorExtension.h>
#include <Forms/ActorValueInfo.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Magic.h>

namespace
{
Hooks::TrampolineOf<34370> RealFinish;

// This needs to be done because the actor value does not update in time
void HookFinish(InvisibilityEffect* apThis)
{
    if (apThis && apThis->pTarget)
    {
        if (Actor* pActor = apThis->pTarget->GetTargetAsActor(); pActor && pActor->GetExtension()->IsCopy())
            pActor->SetActorValue(ActorValueInfo::kInvisibility, 0.f);
    }

    RealFinish(apThis);
}

Hooks::Initializer s_invisibilityEffectsHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(34370, RealFinish, HookFinish);
    });
} // namespace
