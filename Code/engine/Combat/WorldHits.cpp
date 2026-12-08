#include <Combat/WorldHits.h>

#include <Actor.h>
#include <Combat/HitData.h>
#include <Combat/HitOwnership.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <GuestNpcs.h>
#include <RTTI.h>
#include <VersionDb.h>

#include <utility>
#include <HookSwitch.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/References.h>

namespace
{
thread_local HitRules::Source t_source = HitRules::Source::Other;
thread_local bool t_judgedHere = false;

// TESObjectREFR::ProcessHit (38586): its DoDamage is a hit's, the world's when it has no actor aggressor and no mark of
// ours. Queued off the main thread it copies the hit whole (ProcessHit_QueueTask), the mark included, and runs through
// here again.
Hooks::TrampolineOf<38586> RealProcessHit;

uint64_t HookProcessHit(TESObjectREFR* apTarget, HitData* apHit)
{
    if (apHit && t_judgedHere)
        apHit->flags |= HitData::kJudgedHere;
    const bool cWorld = apHit && !(apHit->flags & HitData::kJudgedHere) && !Cast<Actor>(TESObjectREFR::GetByHandle(apHit->aggressor));
    const ScopedSet cScope(t_source, cWorld ? HitRules::Source::WorldHit : HitRules::Source::Hit);
    return RealProcessHit(apTarget, apHit);
}

// Actor::TakeImpactFromBody (38185): a body the actor's own move step met hits it. Judged in that actor's own game,
// not on another player's copy (HitRules::JudgesImpact).
Hooks::TrampolineOf<38185> RealImpactFromBody;

uint64_t HookImpactFromBody(Actor** appThis, uint64_t a2, void* apContact)
{
    Actor* pActor = appThis ? *appThis : nullptr;
    if (pActor && !HitRules::JudgesImpact(HitRules::PartyOf(pActor)))
        return 1;
    const WorldHits::JudgedHere cJudged;
    return RealImpactFromBody(appThis, a2, apContact);
}

// Actor::DoDamage (37335) on a guest's own player from its copy of the host's world hit (its relaunch of a catapult's
// shot): the host's verdict counts, so it does no damage here.
struct GuestsWorldHit : Hooks::Before<37335>
{
    static bool Hook(Actor* apThis, float, Actor* apHitter, bool)
    {
        const auto cHitter = HitRules::PartyOf(apHitter);
        return apThis->formID == 0x14 && cHitter == HitRules::Party::None &&
               HitRules::Of(HitRules::Party::LocalPlayer, cHitter, t_source, GuestNpcs::Session() != 0) == HitRules::Route::Drop;
    }
};

Hooks::Initializer s_worldHitHooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(38586, RealProcessHit, HookProcessHit);
    HOOK_ID(38185, RealImpactFromBody, HookImpactFromBody);
    Hooks::Install<GuestsWorldHit>();
});
} // namespace

HitRules::Source WorldHits::Current() noexcept
{
    return t_source;
}

WorldHits::JudgedHere::JudgedHere() noexcept
    : m_set(t_judgedHere, true)
{
}
