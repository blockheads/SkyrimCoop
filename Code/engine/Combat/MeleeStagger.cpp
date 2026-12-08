#include <Actor.h>
#include <Combat/HitOwnership.h>
#include <Combat/WorldHits.h>
#include <combat/MeleeStaggerEvent.h>
#include <ActorExtension.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <core/RunnerService.h>
#include <VersionDb.h>
#include <core/World.h>

#include <intrin.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>

namespace
{
Hooks::TrampolineOf<37710> RealStagger;

void HookStagger(Actor* apActor, float aMagnitude, Actor* apHitter)
{
    POINTER_SKYRIMSE(uint8_t, s_processHit, 38586);
    // ProcessHit's selected melee reaction (1.6.1170). Spells and other native callers keep their own path.
    if (World::Connected() && _ReturnAddress() == s_processHit.Get() + 0xA62)
        switch (HitRules::Of(HitRules::PartyOf(apActor), HitRules::PartyOf(apHitter), WorldHits::Current()))
        {
        case HitRules::Route::AskOwner:
            // The host's world hit on a player's copy has no hitter: its stagger is not asked.
            if (apHitter)
                World::Post(MeleeStaggerEvent{apActor->formID, apHitter->formID, aMagnitude});
            return;
        case HitRules::Route::Drop:
        case HitRules::Route::Mirror:
            return;
        case HitRules::Route::Apply:
            break;
        }
    RealStagger(apActor, aMagnitude, apHitter);
}

Hooks::Initializer s_meleeStaggerHooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(37710, RealStagger, HookStagger);
});
} // namespace
