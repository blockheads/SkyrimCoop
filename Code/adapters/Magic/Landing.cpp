#include <AI/AIProcess.h>
#include <Effects/ActiveEffect.h>
#include <Forms/BGSPerk.h>
#include <Forms/MagicItem.h>
#include <Forms/SpellItem.h>
#include <Misc/MiddleProcess.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Magic/Recipes.h>
#include <adapters/Magic/ScriptCast.h>
#include <adapters/Magic/Spells.h>
#include <adapters/Scripts/ConditionItem.h>
#include <algorithm>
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

SpellResult ApplyHitSpell(const SpellLanding& aEvent, Actor& aCaster, Actor& aTarget)
{
    auto* selected = HitSpellFor(aCaster, aEvent.spell);
    if (!selected)
        return SpellResult::Refused;
    ENGINE_FUNCTION(apply, 38766);
    const ScopedSet hit(s_hitSpell, selected);
    apply(&aTarget, selected, &aCaster, nullptr);
    return SpellResult::Applied;
}

// This landing for the target's owner to repeat. None: its spell or source exists in this game only.
std::optional<SpellLanding> Describe(const MagicTarget::AddTargetData& aData, ActorLife aFrom, ActorLife aTo,
                                     LandingKind aKind)
{
    const auto& effects = aData.pSpell->listOfEffects;
    const auto entry = std::ranges::find(effects, aData.pEffectItem) - effects.begin();
    if (entry == effects.length || entry > UINT16_MAX)
        return {};
    const auto& point = aData.ExplosionLocation;
    SpellLanding event{aFrom, aTo, 0, aData.pEffectItem->pEffectSetting->formID, static_cast<uint16_t>(entry),
                       aData.fMagnitude, aData.fUnkFloat1, {point.x, point.y, point.z},
                       static_cast<uint8_t>(aData.eCastingSource), aData.bDualCast, aData.bAreaTarget, aKind};
    if (aFrom == ActorLife{})
        event.object = aData.pCaster->formID;
    if (!ReadSpell(event, *aData.pSpell, aData.pSource))
        return {};
    return event;
}

// An object that casts by itself, such as a trap.
TESObjectREFR* ObjectCaster(uint32_t aId)
{
    auto* object = ::Cast<TESObjectREFR>(TESForm::GetById(aId));
    return object && !object->IsDeleted() && !object->IsTemporary() && object->formType != Actor::Type ? object
                                                                                                       : nullptr;
}

// The effect that landed, if this game's spell has the same one.
EffectItem* NamedEffect(const SpellLanding& aEvent, const MagicItem* apSpell)
{
    if (!apSpell || aEvent.entry >= apSpell->listOfEffects.length)
        return nullptr;
    auto* item = apSpell->listOfEffects[aEvent.entry];
    const auto* setting = item ? item->pEffectSetting : nullptr;
    const bool same = setting && setting->formID == aEvent.effect && Kind(*setting) == aEvent.kind;
    return same ? item : nullptr;
}

MagicTarget::AddTargetData Rebuild(const SpellLanding& aEvent, TESObjectREFR* apCaster, MagicItem* apSpell,
                                   EffectItem* apEffect)
{
    MagicTarget::AddTargetData data{};
    data.pCaster = apCaster;
    data.pSpell = apSpell;
    data.pEffectItem = apEffect;
    data.pSource = aEvent.sourceIsSpell ? apSpell : ::Cast<TESBoundObject>(TESForm::GetById(aEvent.source));
    data.ExplosionLocation = NiPoint3(aEvent.point);
    data.fMagnitude = aEvent.magnitude;
    data.fUnkFloat1 = aEvent.strength;
    data.bDualCast = aEvent.dual;
    data.bAreaTarget = aEvent.area;
    data.eCastingSource = static_cast<MagicSystem::CastingSource>(aEvent.hand);
    return data;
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
        // 38766 uses the victim's own caster for the selected perk spell.
        const auto author = s_hitSpell && spell == s_hitSpell && caster == target ? SpellSide::OtherPlayer : source;
        if (!MagicCallbacks::CanInfluence(author, destination, control))
            return false;
    }
    const bool scriptCast = ScriptCast::Matches(aData.pCaster, spell, target);
    const bool objectDirect = !caster && aData.pCaster && !aData.pCaster->IsTemporary() && scriptCast;
    const bool direct = objectDirect || (caster && scriptCast);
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
    const auto* from = view->actors->Find(caster);
    std::optional<SpellLanding> event;
    if ((from || objectDirect) && to && setting && spell && m_canAct())
    {
        event = Describe(aData, from ? from->life : ActorLife{}, to->life, kind);
        if (!event)
            view->input->Unsupported();
    }
    const bool here = step == SpellLandingStep::ShareSuccess;
    const bool taken = here && apReal(apTarget, aData);
    if (event && taken == here && m_canAct())
        view->input->Post(std::move(*event));
    return taken;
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
    if (!target || !target->currentProcess)
        return SpellResult::Missing;
    if (target->IsDead() != (e.kind == LandingKind::Raise) || m_combat.Protected(target))
        return SpellResult::Refused;
    if (!e.object && !caster)
        return SpellResult::Missing;
    auto* source = e.object ? ObjectCaster(e.object) : caster;
    if (!source || (e.object && caster) || (caster && caster->IsDead()))
        return SpellResult::Refused;
    const auto casterSide = e.object ? SpellSide::World : Side(*view, caster);
    if (!MagicCallbacks::MayLand({.from = casterSide, .to = Side(*view, target), .same = caster == target,
                                  .guest = view->guest,
                                  .together = caster && caster != target && m_combat.Together(caster, target),
                                  .kind = e.kind}, e.crafted.has_value()))
        return SpellResult::Refused;
    if (casterSide == SpellSide::OtherPlayer && !m_copies.Trained(e.caster, *caster))
        return SpellResult::Missing;
    if (e.kind == LandingKind::HitSpell)
        return m_copies.Mode(target) == ActorMode::Local ? ApplyHitSpell(e, *caster, *target) : SpellResult::Refused;
    LandingSpell resolved(e);
    auto* spell = resolved.Get();
    auto* item = NamedEffect(e, spell);
    if (!item || Personal(item->pEffectSetting) ||
        !MagicCallbacks::CanInfluence(Side(*view, caster), Side(*view, target), ControlOf(*item->pEffectSetting)))
        return SpellResult::Refused;
    auto data = Rebuild(e, source, spell, item);
    if (e.source && !data.pSource)
        return SpellResult::Refused;
    const bool hostile = caster && spell->iHostileCount > 0 && caster != target;
    {
        const ScopedSet scope(s_add, &data);
        const ScopedSet player(s_playerCaster, Side(*view, caster) == SpellSide::OtherPlayer ? caster : nullptr);
        ENGINE_FUNCTION(add, 34526);
        if (!add(&target->magicTarget, data))
            return SpellResult::Refused;
    }
    resolved.Applied(m_enchantments);
    // 34526 already sent TESMagicEffectApplyEvent. Its listeners can change the world.
    if (Read() != view || !m_canAct())
        return SpellResult::Applied;
    view->input->Changed(e.target);
    return hostile ? SpellResult::Attacked : SpellResult::Applied;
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

bool Spells::Evaluating()
{
    return s_effect;
}

std::optional<bool> Spells::CasterCondition(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                                            Engine::SignatureOf<29924>* apReal)
{
    if (!s_playerCaster || !apItem || DirectTest::Shared(apItem->function))
        return std::nullopt;

    using RunOn = TESConditionItem::RunOn;
    auto* player = PlayerCharacter::Get();
    if (!player)
        return std::nullopt;
    // 34526 and 34062 put the victim in actionRef. Only explicit PlayerRef and implicit PC reads move.
    const bool fixed = (apItem->runOn == RunOn::kReference || apItem->runOn == RunOn::kQuestAlias) &&
                       Subject(*apItem, aParams) == player;
    const auto redirect = DirectTest{apItem->function, fixed}.Redirect();
    auto item = AskOf(*apItem, redirect, *player, *s_playerCaster);
    if (!AsksForPlayer(item))
        return apReal(&item, aParams);

    // Only this comparison needs the singleton as the caster's base.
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
