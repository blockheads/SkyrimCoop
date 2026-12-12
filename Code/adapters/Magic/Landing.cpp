#include <Components/TESCondition.h>
#include <Effects/ActiveEffect.h>
#include <Events.h>
#include <Forms/SpellItem.h>
#include <Forms/TESShout.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Magic/Spells.h>

namespace Coop::Native
{
namespace
{
// Only our particular native add bypasses the intercept. A nested spell is a new landing.
thread_local MagicTarget::AddTargetData* s_add{};
thread_local Actor* s_playerCaster{};
thread_local const SpellLanding* s_heal{};

LandingKind Kind(const MagicItem& aSpell, const EffectSetting& aEffect)
{
    if (aEffect.eArchetype == EffectArchetypes::kSummonCreature)
        return LandingKind::Summon;
    if (aEffect.eArchetype == EffectArchetypes::kReanimate)
        return LandingKind::Raise;
    if (aSpell.formType == FormType::Spell)
    {
        const auto* form = TESForm::GetById(0x3cd34);
        if (form && form->formType == FormType::Shout)
            for (const auto& word : static_cast<const TESShout*>(form)->variations)
                if (word.spell == &aSpell)
                    return LandingKind::ClearSkies;
    }
    return LandingKind::Ordinary;
}
} // namespace
bool Spells::Add(MagicTarget* apTarget, MagicTarget::AddTargetData& aData, Engine::SignatureOf<34526>* apReal) const
{
    if (&aData == s_add)
        return apReal(apTarget, aData);
    const auto view = Read();
    auto* target = view ? apTarget->GetTargetAsActor() : nullptr;
    if (!target)
        return apReal(apTarget, aData);
    auto* caster = ::Cast<Actor>(aData.pCaster);
    auto* spell = aData.pSpell;
    const auto* setting = aData.pEffectItem ? aData.pEffectItem->pEffectSetting : nullptr;
    const auto kind = spell && setting ? Kind(*spell, *setting) : LandingKind::Ordinary;
    const auto step = MagicCallbacks::Landing({Side(*view, caster), Side(*view, target), caster == target, view->guest,
                                               Personal(setting),
                                               caster && caster != target && m_combat.Together(caster, target), kind});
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
    const auto* from = view->actors->Find(caster);
    if (!from || !to || !setting || !spell || !m_canAct())
        return step == SpellLandingStep::ShareSuccess && apReal(apTarget, aData);
    uint32_t index = 0;
    while (index < spell->listOfEffects.length && spell->listOfEffects[index] != aData.pEffectItem)
        ++index;
    if (index == spell->listOfEffects.length || index > UINT16_MAX)
        return step == SpellLandingStep::ShareSuccess && apReal(apTarget, aData);
    const bool heal = spell->IsHealingSpell();
    const auto& point = aData.ExplosionLocation;
    const SpellLanding event{from->life,
                             to->life,
                             spell->formID,
                             setting->formID,
                             static_cast<uint16_t>(index),
                             aData.fMagnitude,
                             aData.fUnkFloat1,
                             {point.x, point.y, point.z},
                             static_cast<uint8_t>(aData.eCastingSource),
                             aData.bDualCast,
                             aData.bAreaTarget,
                             heal && caster->HasPerk(0x581f8),
                             heal && caster->HasPerk(0x581f9),
                             kind,
                             aData.pSource && aData.pSource->formID < 0xff000000 ? aData.pSource->formID : 0};
    if (step == SpellLandingStep::ShareSuccess && !apReal(apTarget, aData))
        return false;
    if (m_canAct())
        view->input->Post(event);
    return step == SpellLandingStep::ShareSuccess;
}
SpellResult Spells::Apply(const SpellLanding& e)
{
    const auto view = Read();
    if (!view || !m_canAct())
        return SpellResult::Refused;
    auto* spell = ::Cast<MagicItem>(TESForm::GetById(e.spell));
    if (!spell || e.entry >= spell->listOfEffects.length)
        return SpellResult::Refused;
    auto* item = spell->listOfEffects[e.entry];
    if (!item || !item->pEffectSetting || item->pEffectSetting->formID != e.effect || Personal(item->pEffectSetting) ||
        Kind(*spell, *item->pEffectSetting) != e.kind)
        return SpellResult::Refused;
    const auto from = view->actors->Resolve(e.caster);
    const auto to = view->actors->Resolve(e.target);
    auto* caster = from.Get();
    auto* target = to.Get();
    if (!caster || !target || !target->currentProcess)
        return SpellResult::Missing;
    if (caster->IsDead() || target->IsDead() != (e.kind == LandingKind::Raise) || m_combat.Protected(target) ||
        (caster != target && m_combat.Together(caster, target)))
        return SpellResult::Refused;
    // The shout's player-only script must run on the weather authority.
    if (e.kind == LandingKind::ClearSkies)
    {
        caster = target = PlayerCharacter::Get();
        if (!caster)
            return SpellResult::Missing;
    }
    MagicTarget::AddTargetData data{};
    data.pCaster = caster;
    data.pSpell = spell;
    data.pEffectItem = item;
    if (e.source)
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
    const bool hostile = spell->iHostileCount > 0 && caster != target;
    {
        const ScopedSet scope(s_add, &data);
        const ScopedSet player(s_playerCaster, caster == PlayerCharacter::Get() ? nullptr : caster);
        const ScopedSet heal(s_heal, spell->IsHealingSpell() ? &e : nullptr);
        ENGINE_FUNCTION(add, 34526);
        if (!add(&target->magicTarget, data))
            return SpellResult::Refused;
    }
    // Actor's 38786 normally raises this after the base add. Let listeners cast independently.
    if (Read() != view || !m_canAct())
        return SpellResult::Applied;
    const TESMagicEffectApplyEvent event{target, caster, e.effect};
    events->magicEffectApplyEvent.PushEvent(&event);
    view->input->Changed(e.target);
    return hostile ? SpellResult::Attacked : SpellResult::Applied;
}
void Spells::Adjust(ActiveEffect* apEffect, Actor* apCaster, MagicTarget* apTarget)
{
    if (s_heal && s_heal->regeneration && s_add && s_add->pCaster == apCaster &&
        apEffect->pEffect == s_add->pEffectItem && apEffect->pTarget == apTarget)
        apEffect->fMagnitude *= 1.5f;
}
bool Spells::Perk(Actor* apCaster, TESForm* apPerk, double* apResult)
{
    if (!s_heal || !s_heal->respite || apCaster != s_playerCaster || !apPerk || apPerk->formID != 0x581f9)
        return false;
    if (apResult)
        *apResult = 1.;
    return true;
}
void Spells::Evaluate(ActiveEffect* apEffect, float aDelta, bool aForce, Engine::SignatureOf<34062>* apReal) const
{
    if (!(apEffect->uiFlags & 0x80) && !apEffect->pDisplacementSpell)
        return apReal(apEffect, aDelta, aForce);
    const auto view = Read();
    if (!view || !view->actors->copies.contains(apEffect->hCaster))
        return apReal(apEffect, aDelta, aForce);
    const Reference caster(apEffect->hCaster);
    const auto* body = view->actors->Find(caster.Get());
    const ScopedSet scope(s_playerCaster, body && body->side == CombatSide::OtherPlayer ? caster.Get() : nullptr);
    apReal(apEffect, aDelta, aForce);
}
std::optional<bool> Spells::CasterCondition(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                       Engine::SignatureOf<29924>* apReal)
{
    // GetIsID Player compares the base. The remote player's temporary NPC has a different one.
    if (!s_playerCaster || !apItem || apItem->function != 72 || !apItem->params[0] || apItem->params[0] != TESForm::GetById(7))
        return {};
    auto params = aParams;
    if (params.targetRef == s_playerCaster)
        params.targetRef = PlayerCharacter::Get();
    if (params.actionRef == s_playerCaster)
        params.actionRef = PlayerCharacter::Get();
    return apReal(apItem, params);
}
} // namespace Coop::Native
