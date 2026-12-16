#include <AI/AIProcess.h>
#include <Components/TESCondition.h>
#include <Effects/ActiveEffect.h>
#include <Events.h>
#include <Forms/BGSPerk.h>
#include <Forms/MagicItem.h>
#include <Forms/SpellItem.h>
#include <Forms/TESQuest.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Magic/Recipes.h>
#include <adapters/Magic/ScriptCast.h>
#include <adapters/Magic/Spells.h>
#include <scripts/DirectTypes.h>
#include <utility>

namespace Coop::Native
{
namespace
{
// Only our particular native add bypasses the intercept. A nested spell is a new landing.
thread_local MagicTarget::AddTargetData* s_add{};
thread_local Actor* s_playerCaster{};
thread_local bool s_effect{};
thread_local SpellItem* s_hitSpell{};

// Check the possible results of 23542 without rolling the attacker's conditions again.
SpellItem* HitSpellFor(const Actor& aCaster, uint32_t aSpell)
{
    const auto* process = aCaster.currentProcess;
    const auto* middle = process ? process->middleProcess : nullptr;
    if (!middle || !middle->perkEntries)
        return nullptr;
    for (const auto point : {51, 52})
        for (const auto* entry : middle->perkEntries[point])
        {
            using Data = BGSEntryPointFunctionDataSpellItem;
            if (!entry || entry->function != BGSEntryPointPerkEntry::kSelectSpell || !entry->data ||
                entry->data->GetType() != Data::kType)
                continue;
            auto* spell = static_cast<const Data*>(entry->data)->spell;
            if (spell && spell->formID == aSpell && !spell->IsDeleted())
                return spell;
        }
    return nullptr;
}

ControlEffect ControlOf(const EffectSetting& aEffect)
{
    using namespace EffectArchetypes;
    switch (aEffect.eArchetype)
    {
    case kCalm:
    case kDemoralize:
    case kFrenzy:
    case kTurnUndead:
        return ControlEffect::Mind;
    case kCommandSummoned:
    case kReanimate:
        return ControlEffect::Command;
    default:
        return ControlEffect::None;
    }
}

LandingKind Kind(const EffectSetting& aEffect)
{
    if (aEffect.eArchetype == EffectArchetypes::kSummonCreature)
        return LandingKind::Summon;
    if (aEffect.eArchetype == EffectArchetypes::kReanimate)
        return LandingKind::Raise;
    return LandingKind::Ordinary;
}
} // namespace
bool Spells::HitSpell(Actor* apVictim, SpellItem* apSpell, Actor* apAttacker) const
{
    // At these three calls the perk has already chosen a spell. Inside 38766
    // Skyrim switches to the victim's own caster, so 34526 alone loses the attacker.
    const auto view = Read();
    if (!view || !m_canAct() || !apVictim || !apSpell || !apAttacker)
        return false;
    const auto step = MagicCallbacks::Landing({Side(*view, apAttacker), Side(*view, apVictim), apAttacker == apVictim,
                                               view->guest, false, m_combat.Together(apAttacker, apVictim),
                                               LandingKind::HitSpell});
    if (step == SpellLandingStep::Native)
        return false;
    if (step == SpellLandingStep::AskOwner)
    {
        const auto* from = view->actors->Find(apAttacker);
        const auto* to = view->actors->Find(apVictim);
        if (from && to && !apSpell->IsTemporary())
            view->input->Post(SpellLanding{.caster = from->life, .target = to->life, .spell = apSpell->formID,
                                           .kind = LandingKind::HitSpell});
        else
            view->input->Unsupported();
    }
    return true;
}

bool Spells::Add(MagicTarget* apTarget, MagicTarget::AddTargetData& aData, Engine::SignatureOf<34526>* apReal) const
{
    const ScopedSet effect(s_effect, true);
    if (&aData == s_add)
        return apReal(apTarget, aData);
    const ScopedSet<Actor*> nested(s_playerCaster, nullptr);
    const auto view = Read();
    auto* target = view && m_canAct() ? apTarget->GetTargetAsActor() : nullptr;
    if (!target)
        return apReal(apTarget, aData);
    auto* caster = ::Cast<Actor>(aData.pCaster);
    const ScopedSet<Actor*> player(s_playerCaster, m_copies.PlayerCopy(caster) ? caster : nullptr);
    auto* spell = aData.pSpell;
    const auto* setting = aData.pEffectItem ? aData.pEffectItem->pEffectSetting : nullptr;
    const auto kind = setting ? Kind(*setting) : LandingKind::Ordinary;
    const auto source = Side(*view, caster);
    const auto destination = Side(*view, target);
    const auto control = setting ? ControlOf(*setting) : ControlEffect::None;
    if (control != ControlEffect::None)
    {
        const auto author = MagicCallbacks::Author(source, s_hitSpell && spell == s_hitSpell, caster == target);
        if (!MagicCallbacks::CanInfluence(author, destination, control))
            return false;
    }
    const bool direct = !caster && aData.pCaster && !aData.pCaster->IsTemporary() &&
                        ScriptCast::Matches(aData.pCaster, spell, target);
    const auto step = MagicCallbacks::Landing({source, destination, caster == target, view->guest, Personal(setting),
                                               caster && caster != target && m_combat.Together(caster, target), kind,
                                               direct});
    if (step == SpellLandingStep::Ignore)
        return false;
    const auto* to = view->actors->Find(target);
    if (step == SpellLandingStep::Native)
    {
        const bool taken = apReal(apTarget, aData);
        if (taken && to && m_canAct())
            view->input->Changed(to->life);
        return taken;
    }
    const bool here = MagicCallbacks::LandsHere(step);
    const auto* from = view->actors->Find(caster);
    if ((!from && !direct) || !to || !setting || !spell || !m_canAct())
        return here && apReal(apTarget, aData);
    uint32_t index = 0;
    while (index < spell->listOfEffects.length && spell->listOfEffects[index] != aData.pEffectItem)
        ++index;
    if (index == spell->listOfEffects.length || index > UINT16_MAX)
    {
        view->input->Unsupported();
        return here && apReal(apTarget, aData);
    }
    const auto& point = aData.ExplosionLocation;
    SpellLanding event{from ? from->life : ActorLife{}, to->life, 0, setting->formID, static_cast<uint16_t>(index),
                       aData.fMagnitude, aData.fUnkFloat1, {point.x, point.y, point.z},
                       static_cast<uint8_t>(aData.eCastingSource), aData.bDualCast, aData.bAreaTarget, kind};
    if (direct)
        event.object = aData.pCaster->formID;
    if (!ReadSpell(event, *spell, aData.pSource))
    {
        view->input->Unsupported();
        return here && apReal(apTarget, aData);
    }
    if (here && !apReal(apTarget, aData))
        return false;
    if (m_canAct())
        view->input->Post(std::move(event));
    return here;
}
SpellResult Spells::Apply(const SpellLanding& e)
{
    const auto view = Read();
    if (!view || !m_canAct())
        return SpellResult::Refused;
    const auto from = view->actors->Resolve(e.caster);
    const auto to = view->actors->Resolve(e.target);
    auto* caster = from.Get();
    auto* target = to.Get();
    TESObjectREFR* source = caster;
    LandingTarget facts;
    facts.kind = e.kind;
    facts.present = target && target->currentProcess;
    facts.dead = facts.present && target->IsDead();
    if (facts.MatchesLife())
        facts.protect = m_combat.Protected(target);
    facts.byObject = e.object != 0;
    facts.caster = caster != nullptr;
    if (facts.ReadSource())
    {
        if (facts.byObject)
        {
            source = ::Cast<TESObjectREFR>(TESForm::GetById(e.object));
            facts.object = source && !source->IsDeleted() && !source->IsTemporary() && source->formType != Actor::Type;
            facts.here = target == PlayerCharacter::Get();
        }
        else if (caster)
        {
            facts.casterDead = caster->IsDead();
            if (!facts.casterDead)
                facts.from = Side(*view, caster);
            if (facts.RemoteCaster() && caster != target)
                facts.together = m_combat.Together(caster, target);
            if (facts.ReadTraining())
                facts.trained = m_copies.Trained(e.caster, *caster);
            if (e.kind == LandingKind::HitSpell && facts.trained)
                facts.mode = m_copies.Mode(target);
        }
    }
    switch (MagicCallbacks::Check(facts))
    {
    case LandingCheck::Wait:
        return SpellResult::Missing;
    case LandingCheck::Refuse:
        return SpellResult::Refused;
    case LandingCheck::Ready:
        break;
    }
    if (e.kind == LandingKind::HitSpell)
    {
        if (!caster)
            return SpellResult::Missing;
        auto* selected = HitSpellFor(*caster, e.spell);
        if (!selected)
            return SpellResult::Refused;
        ENGINE_FUNCTION(apply, 38766);
        const ScopedSet hit(s_hitSpell, selected);
        apply(target, selected, caster, nullptr);
        return SpellResult::Applied;
    }
    LandingSpell resolved(e);
    auto* spell = resolved.Get();
    if (!spell || e.entry >= spell->listOfEffects.length)
        return SpellResult::Refused;
    auto* item = spell->listOfEffects[e.entry];
    if (!item || !item->pEffectSetting || item->pEffectSetting->formID != e.effect || Personal(item->pEffectSetting) ||
        Kind(*item->pEffectSetting) != e.kind ||
        !MagicCallbacks::CanInfluence(Side(*view, caster), Side(*view, target), ControlOf(*item->pEffectSetting)))
        return SpellResult::Refused;
    MagicTarget::AddTargetData data{};
    data.pCaster = source;
    data.pSpell = spell;
    data.pEffectItem = item;
    if (e.sourceIsSpell)
        data.pSource = spell;
    else if (e.source)
    {
        data.pSource = ::Cast<TESBoundObject>(TESForm::GetById(e.source));
        if (!data.pSource)
            return SpellResult::Refused;
    }
    data.ExplosionLocation.x = e.point[0];
    data.ExplosionLocation.y = e.point[1];
    data.ExplosionLocation.z = e.point[2];
    data.fMagnitude = e.magnitude;
    data.fUnkFloat1 = e.strength;
    data.bDualCast = e.dual;
    data.bAreaTarget = e.area;
    data.eCastingSource = static_cast<MagicSystem::CastingSource>(e.hand);
    auto* events = EventDispatcherManager::Get();
    if (!events)
        return SpellResult::Missing;
    const auto landed = MagicCallbacks::Landed(caster != nullptr, caster == target, spell->iHostileCount);
    {
        const ScopedSet scope(s_add, &data);
        const ScopedSet player(s_playerCaster, caster);
        ENGINE_FUNCTION(add, 34526);
        if (!add(&target->magicTarget, data))
            return SpellResult::Refused;
    }
    resolved.Applied(m_enchantments);
    // Actor's 38786 normally raises this after the base add. Let listeners cast independently.
    if (Read() != view || !m_canAct())
        return SpellResult::Applied;
    const TESMagicEffectApplyEvent event{target, source, e.effect};
    events->magicEffectApplyEvent.PushEvent(&event);
    view->input->Changed(e.target);
    return landed;
}
bool Spells::CopyPerks(const Actor* apActor) const
{
    // A process rebuild must not queue the bulk perk visitor on a player copy.
    return m_copies.PlayerCopy(apActor);
}
void Spells::Evaluate(ActiveEffect* apEffect, float aDelta, bool aForce, Engine::SignatureOf<34062>* apReal) const
{
    if (!(apEffect->uiFlags & 0x80) && !apEffect->pDisplacementSpell)
        return apReal(apEffect, aDelta, aForce);
    const ScopedSet effect(s_effect, true);
    const ScopedSet<Actor*> nested(s_playerCaster, nullptr);
    const auto view = Read();
    if (!view || !m_canAct() || !view->actors->copies.contains(apEffect->hCaster))
        return apReal(apEffect, aDelta, aForce);
    const Reference caster(apEffect->hCaster);
    const auto* body = view->actors->Find(caster.Get());
    const ScopedSet scope(s_playerCaster, body && body->side == CombatSide::OtherPlayer ? caster.Get() : nullptr);
    apReal(apEffect, aDelta, aForce);
}
std::optional<bool> Spells::CasterCondition(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                       Engine::SignatureOf<29924>* apReal)
{
    if (!s_effect)
        return {};
    if (!s_playerCaster || !apItem || DirectTest::Shared(apItem->function))
        return apReal(apItem, aParams);

    using RunOn = TESConditionItem::RunOn;
    auto* player = PlayerCharacter::Get();
    if (!player)
        return apReal(apItem, aParams);
    // 34526 and 34062 put the victim in actionRef. Only explicit PlayerRef and implicit PC reads move.
    const bool fixed = (apItem->runOn == RunOn::kReference &&
                        apItem->runOnRefHandle == player->GetHandle().handle.iBits) ||
                       (apItem->runOn == RunOn::kQuestAlias && aParams.quest &&
                        aParams.quest->GetAliasedRef(apItem->dataId) == player);
    const auto redirect = DirectTest{apItem->function, fixed}.Redirect();
    TESConditionItem item = *apItem;
    item.function = redirect.function;
    if (redirect.runOnCharacter)
    {
        item.runOn = RunOn::kReference;
        item.runOnRefHandle = s_playerCaster->GetHandle().handle.iBits;
    }
    const CasterArguments arguments{item.function, item.flags.usesAliases != 0, item.flags.usePackData != 0};
    if (arguments.SubstitutePlayer())
        for (auto& param : item.params)
            if (param == player)
                param = s_playerCaster;
    const bool playerBase = arguments.ReadsBase() && item.params[0] && item.params[0] == TESForm::GetById(7);
    if (!arguments.UseSingleton(playerBase))
        return apReal(&item, aParams);

    // GetIsID(Player) compares the base. Only this comparison needs the singleton as the caster's base.
    auto params = aParams;
    if (params.targetRef == s_playerCaster)
        params.targetRef = player;
    if (params.actionRef == s_playerCaster)
        params.actionRef = player;
    if (redirect.runOnCharacter)
        item.runOnRefHandle = player->GetHandle().handle.iBits;
    return apReal(&item, params);
}
} // namespace Coop::Native
