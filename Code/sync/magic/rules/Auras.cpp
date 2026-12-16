#include <magic/rules/Auras.h>
#include <magic/rules/Casting.h>

namespace Coop
{
namespace
{
const Representation* Present(const CopyView& aView, ActorLife aBody)
{
    const auto row = aView.actors.find(aBody.actor);
    return row != aView.actors.end() && row->second.record.actor.body == aBody ? &row->second : nullptr;
}

bool Living(const CopyView& aView, ActorLife aBody)
{
    const auto* row = Present(aView, aBody);
    return row && !row->record.actor.state.dead;
}

MagicStep PlanLanding(const CopyView& aView, const SpellLanding& aEffect, const AuraState* apCaster,
                      const ShownAura* apShown)
{
    const auto* target = Present(aView, aEffect.target);
    if ((!aEffect.object && !Living(aView, aEffect.caster)) || !target ||
        target->record.actor.state.dead != (aEffect.kind == LandingKind::Raise))
        return MagicStep::Drop;
    // The caster's perks and skills must be on its copy before they scale the effect.
    if (apCaster && apCaster->training &&
        (!apShown || apShown->needed.Any() || apShown->binding.body != aEffect.caster))
        return MagicStep::Wait;
    return MagicStep::Run;
}
} // namespace

AuraScan ScanAuras(const CopyView& aView, SubjectId aCursor, uint64_t aNext, uint64_t aNow)
{
    // Changes normally wake their holder. Also cover saves, command changes,
    // and effects already running when the port first attached.
    AuraScan scan{{}, aCursor, aNext};
    if (aNow < aNext)
        return scan;
    auto it = aView.actors.upper_bound(aCursor);
    for (; it != aView.actors.end() && scan.bodies.size() < 12; ++it)
    {
        scan.cursor = it->first;
        if (it->second.record.owner == aView.here)
            scan.bodies.push_back(it->first);
    }
    if (it == aView.actors.end())
    {
        scan.cursor = {};
        scan.next = aNow + 300;
    }
    return scan;
}

bool ReportsAura(const AuraState* apSeen, const AuraState& aState)
{
    return apSeen ? *apSeen != aState : !EmptyEffects(aState);
}

TrainingChanges MergeTraining(const TrainingChanges& aNeeded, const AuraState* apOld, const AuraState& aNext)
{
    if (!apOld || apOld->body != aNext.body || !apOld->training || !aNext.training)
        return TrainingChanges::All();
    // Several notices can arrive before the next frame or while the actor is unavailable.
    return {aNeeded.skills || apOld->training->skills != aNext.training->skills,
            aNeeded.perks || apOld->training->perks != aNext.training->perks,
            aNeeded.spells || apOld->training->spells != aNext.training->spells,
            aNeeded.shouts || apOld->training->shouts != aNext.training->shouts};
}

std::optional<ShownAura> RefreshAura(const ShownAura& aShown, const AuraState& aState, const Representation* apCopy,
                                     uint64_t aNow)
{
    if (!apCopy || !apCopy->ready || !apCopy->binding || (aState.raised && apCopy->record.actor.state.dead))
        return {};
    const bool skills = aState.training && aShown.skillRevision != apCopy->skillRevision;
    if (aShown.binding == *apCopy->binding && !skills && aNow < aShown.check)
        return {};
    // A new registration is a new native actor, without any of the previous one's effects.
    auto next = aShown.binding.registration == apCopy->binding->registration ? aShown : ShownAura{};
    next.binding = *apCopy->binding;
    next.check = aNow + 500;
    next.needed.skills |= skills;
    next.skillRevision = apCopy->skillRevision;
    return next;
}

TrainingChanges TrainingDue(const ShownAura& aShown, const AuraState& aState, bool aTrained)
{
    if (!aState.training)
        return {};
    return aTrained ? aShown.needed : TrainingChanges::All();
}

ShownAura FinishAura(const ShownAura& aShown, const AuraState& aState)
{
    auto next = aShown;
    next.drawn = aState.drawn;
    next.installed = !aState.drawn.empty() || aState.commander != ActorLife{} || aState.invisibility > 0.f ||
                     aState.training.has_value();
    if (!next.installed && !aState.raised)
        next.check = UINT64_MAX;
    return next;
}

MagicPlan PlanMagic(const CopyView& aView, const MagicEvent& aEvent, uint64_t aUntil, const AuraState* apCaster,
                    const ShownAura* apShown, uint64_t aNow)
{
    const auto until = aUntil ? aUntil : aNow + 1000;
    if (aNow >= until)
        return {MagicStep::Expire, until};
    const auto run = [&](bool aRun) { return MagicPlan{aRun ? MagicStep::Run : MagicStep::Drop, until}; };
    if (const auto* effect = std::get_if<SpellLanding>(&aEvent))
        return {PlanLanding(aView, *effect, apCaster, apShown), until};
    if (const auto* use = std::get_if<HealUse>(&aEvent))
        return run(use->caster == aView.local && Present(aView, use->target));
    if (const auto* cast = std::get_if<HandCast>(&aEvent))
        return run(Living(aView, cast->caster));
    if (const auto* shot = std::get_if<SpellFlight>(&aEvent))
        return run(shot->shooter == ActorLife{} || Present(aView, shot->shooter));
    const auto* flash = std::get_if<EffectBurst>(&aEvent);
    return run(flash && Present(aView, flash->body));
}

bool RetriesMagic(SpellResult aResult)
{
    return aResult == SpellResult::Missing;
}

bool ProvokesFight(SpellResult aResult, const Representation* apTarget)
{
    return aResult == SpellResult::Attacked && apTarget && !apTarget->record.player;
}
} // namespace Coop
