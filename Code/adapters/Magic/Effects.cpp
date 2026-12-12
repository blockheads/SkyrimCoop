#include <AI/AIProcess.h>
#include <Effects/ActiveEffect.h>
#include <Effects/DrawnEffects.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/MagicItem.h>
#include <Forms/SpellItem.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <Utils.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Magic/Spells.h>
#include <adapters/Saves/Talents.h>
#include <algorithm>
#include <cmath>

namespace Coop::Native
{
namespace
{
const EffectSetting* Setting(const ActiveEffect& aEffect)
{
    const auto* item = static_cast<const EffectItem*>(aEffect.pEffect);
    return item ? item->pEffectSetting : nullptr;
}
bool Flashing(const EffectSetting& aSetting, float aDuration)
{
    return MagicCallbacks::Flash(aSetting.pHitShader || aSetting.pHitArt, aSetting.flags & EffectSetting::kNoHitEffect,
                                 aSetting.flags & EffectSetting::kFXPersist, aDuration,
                                 aSetting.castType == MagicSystem::FIRE_AND_FORGET);
}
void Draw(Actor* apActor, const EffectSetting& aEffect, float aDuration, std::span<const uint32_t> aPlaying)
{
    const auto missing = [&](const TESForm* apForm) {
        return apForm && std::ranges::find(aPlaying, apForm->formID) == aPlaying.end();
    };
    ENGINE_FUNCTION(shader, 19872);
    ENGINE_FUNCTION(art, 22769);
    if (missing(aEffect.pHitShader))
        shader(apActor, aEffect.pHitShader, aDuration, nullptr, false, false, nullptr, false);
    if (missing(aEffect.pHitArt))
        art(apActor, aEffect.pHitArt, aDuration, nullptr, false, false, nullptr, false);
}
} // namespace
void Spells::Visual(ActiveEffect* apEffect, bool aStart, bool aStop) const
{
    const auto* setting = aStop ? nullptr : Setting(*apEffect);
    const bool flash = setting && Flashing(*setting, apEffect->fDuration);
    // Record even before joining, so an effect already running at admission has a name.
    if (aStop)
        DrawnEffects::Forget(apEffect->VisualsController());
    else if (setting && !flash && !Personal(setting) && (setting->flags & EffectSetting::kFXPersist))
        DrawnEffects::Record(apEffect->VisualsController(), setting->formID);
    const auto view = Read();
    if (!view || !m_canAct())
        return;
    auto* holder = apEffect->pTarget ? apEffect->pTarget->GetTargetAsActor() : nullptr;
    if (const auto* body = view->actors->Find(holder))
        view->input->Changed(body->life);
    if (!apEffect->hVisualsTarget)
        return;
    const Reference target(apEffect->hVisualsTarget);
    if (const auto* body = view->actors->Find(target.Get()))
    {
        if (holder != target.Get())
            view->input->Changed(body->life);
        if (aStart && flash && !Personal(setting) && (body->side == CombatSide::Here || body->side == CombatSide::Npc))
            view->input->Post(EffectBurst{body->life, setting->formID});
    }
}
std::optional<AuraState> Spells::Observe(ActorLife aBody) const
{
    const auto view = Read();
    if (!view || !m_canAct())
        return {};
    const auto ref = view->actors->Resolve(aBody);
    auto* actor = ref.Get();
    auto* lists = ProcessLists::Get();
    if (!actor || !lists)
        return {};
    AuraState state{aBody};
    if (auto* player = PlayerCharacter::Get(); player && player == actor)
    {
        auto& training = state.training.emplace();
        const auto& values = EngineVirtual(player->actorValueOwner);
        static_assert(ActorValueInfo::kEnchanting - ActorValueInfo::kOneHanded + 1 ==
                      std::tuple_size_v<decltype(training.skills)>);
        for (uint32_t i = 0; i < training.skills.size(); ++i)
        {
            const auto id = ActorValueInfo::kOneHanded + i;
            training.skills[i] = {values.GetBaseValue(id), values.GetPermanentValue(id), values.GetValue(id)};
        }
        ReadPerksAndSpells(*player, training.perks, training.spells);
    }
    state.invisibility = std::max(0.f, actor->GetActorValue(ActorValueInfo::kInvisibility));
    if (actor->currentProcess && actor->currentProcess->middleProcess &&
        actor->currentProcess->middleProcess->commandingActor)
    {
        const Reference leader(actor->currentProcess->middleProcess->commandingActor.handle.iBits);
        if (const auto* commander = view->actors->Find(leader.Get()))
            state.commander = commander->life;
    }
    state.raised = ActorState::LifeStateOf(actor->actorState.flags1) == ActorState::kLifeReanimated;
    if (auto* effects = actor->GetActiveEffects())
        for (const auto* effect : *effects)
        {
            if (!effect || effect->uiFlags & 0x40000)
                continue;
            const auto* setting = Setting(*effect);
            if (!setting || Personal(setting) || setting->formID >= 0xff000000 || !setting->formID)
                continue;
            const auto id = effect->pSpell ? effect->pSpell->formID : 0;
            state.held.push_back({id < 0xff000000 ? id : 0, setting->formID});
            if (state.held.size() == 256)
                break;
        }
    state.drawn = lists->GetDrawnEffectIds(actor->GetHandle().handle.iBits);
    std::erase_if(state.drawn, [](uint32_t aId) { return aId >= 0xff000000; });
    if (state.drawn.size() > 128)
        state.drawn.resize(128);
    return state;
}
std::optional<bool> Spells::Has(MagicTarget* apTarget, MagicItem* apSpell, EffectSetting* apEffect,
                                BGSKeyword* apKeyword, MagicItem** appFound) const
{
    const auto view = Read();
    if (!view || !apTarget)
        return {};
    const auto* body = view->actors->Find(apTarget->GetTargetAsActor());
    if (!body || (body->side != CombatSide::OtherPlayer && body->side != CombatSide::NpcCopy))
        return {};
    if (appFound)
        *appFound = nullptr;
    const auto it = view->copies->find(body->life.actor);
    if (it == view->copies->end() || it->second.body != body->life)
        return false;
    for (const auto& held : it->second.held)
    {
        if ((apSpell && held.spell == apSpell->formID) || (apEffect && held.effect == apEffect->formID))
            return true;
        if (!apKeyword)
            continue;
        auto* setting = ::Cast<EffectSetting>(TESForm::GetById(held.effect));
        if (setting && setting->keywordForm.count && EngineVirtual(setting->keywordForm).Contains(apKeyword))
        {
            if (appFound && held.spell)
                *appFound = ::Cast<MagicItem>(TESForm::GetById(held.spell));
            return true;
        }
    }
    return false;
}
SpellResult Spells::Flash(const EffectBurst& aFlash)
{
    const auto view = Read();
    if (!view || !m_canAct())
        return SpellResult::Refused;
    const auto target = view->actors->Resolve(aFlash.body);
    if (!target.Get() || !target.Get()->GetNiNode())
        return SpellResult::Missing;
    const auto* effect = ::Cast<EffectSetting>(TESForm::GetById(aFlash.effect));
    if (!effect || Personal(effect) || !Flashing(*effect, 0.f))
        return SpellResult::Refused;
    Draw(target.Get(), *effect, 0.f, {});
    return SpellResult::Applied;
}
bool Spells::Trained(ActorLife aBody) const
{
    const auto ref = m_copies.ResolveBody(aBody);
    return ref.Get() && m_copies.Trained(aBody, *ref.Get());
}
std::optional<uint32_t> Spells::Train(ActorLife aBody, const PlayerTraining& aTraining, TrainingChanges aChanges)
{
    const auto ref = m_copies.ResolveBody(aBody);
    if (!ref.Get() || !m_canAct())
        return {};
    auto& copy = *ref.Get();
    std::optional<uint32_t> skipped{0};
    if (aChanges.perks)
        skipped = m_copies.SetPerks(aBody, copy, aTraining.perks);
    if (skipped && aChanges.spells)
    {
        // HasSpell reads the added list. 38716 would also run the ability again.
        std::vector<SpellItem*> spells;
        spells.reserve(aTraining.spells.size());
        for (const auto id : aTraining.spells)
            if (auto* spell = ::Cast<SpellItem>(TESForm::GetById(id)))
                spells.push_back(spell);
        copy.addedSpells.Assign(spells);
    }
    if (!skipped || !aChanges.skills)
        return skipped;
    // Write the actor's values, never the shared race or class. ForceActorValue
    // takes the desired total and accounts for any equipment already on the copy.
    auto& values = EngineVirtual(copy.actorValueOwner);
    for (uint32_t i = 0; i < aTraining.skills.size(); ++i)
    {
        const auto id = ActorValueInfo::kOneHanded + i;
        const auto& skill = aTraining.skills[i];
        if (values.GetBaseValue(id) != skill.base)
            values.SetBaseValue(id, skill.base);
        copy.ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, id, skill.permanent);
        copy.ForceActorValue(ActorValueOwner::ForceMode::TEMPORARY, id, skill.current);
    }
    return skipped;
}
bool Spells::Present(const AuraState& aState, std::span<const uint32_t> aPrevious)
{
    const auto view = Read();
    if (!view)
        return false;
    const auto ref = view->actors->Resolve(aState.body);
    auto* actor = ref.Get();
    auto* lists = ProcessLists::Get();
    if (!actor || !lists)
        return false;
    if (!aState.training && Side(*view, actor) == SpellSide::OtherPlayer)
    {
        m_copies.ClearPerks(aState.body, *actor);
        actor->addedSpells.Assign({});
    }
    const auto previousInvisibility = actor->GetActorValue(ActorValueInfo::kInvisibility);
    if (previousInvisibility > 0.f || aState.invisibility > 0.f)
    {
        if (!actor->GetNiNode() || !actor->currentProcess)
            return false;
        actor->ForceActorValue(ActorValueOwner::ForceMode::TEMPORARY, ActorValueInfo::kInvisibility, aState.invisibility);
        // 34369 and 34370 use the total remaining strength, including overlapping effects.
        if (aState.invisibility > 0.f)
        {
            ENGINE_FUNCTION(low, 11412);
            ENGINE_FUNCTION(high, 11413);
            actor->SetAlpha(1.f);
            actor->SetRefraction(true, std::lerp(low(), high(), std::min(aState.invisibility * .01f, 1.f)));
        }
        else
        {
            actor->SetRefraction(true, 0.f);
            actor->UpdateAlpha();
        }
    }
    const auto leader = view->actors->Resolve(aState.commander);
    if (actor->currentProcess && actor->currentProcess->middleProcess)
    {
        const auto& previous = actor->currentProcess->middleProcess->commandingActor;
        if (leader.Get())
        {
            const auto handle = leader.Get()->GetHandle();
            if (previous.handle.iBits != handle.handle.iBits)
                actor->SetCommandingActor(handle);
        }
        else if (previous && aState.commander == ActorLife{})
            actor->SetCommandingActor({});
    }
    for (const auto old : aPrevious)
    {
        if (std::ranges::find(aState.drawn, old) != aState.drawn.end())
            continue;
        const auto* effect = ::Cast<EffectSetting>(TESForm::GetById(old));
        if (!effect)
            continue;
        if (effect->pHitShader)
            lists->StopEffectShader(actor, effect->pHitShader);
        if (effect->pHitArt)
            lists->StopArtObject(actor, effect->pHitArt);
    }
    if (aState.drawn.empty())
        return true;
    if (!actor->GetNiNode())
        return false;
    const auto playing = lists->GetPlayingVisualFormIds(actor->GetHandle().handle.iBits);
    for (const auto id : aState.drawn)
    {
        const auto* effect = ::Cast<EffectSetting>(TESForm::GetById(id));
        if (effect && (effect->flags & EffectSetting::kFXPersist) && !(effect->flags & EffectSetting::kNoHitEffect) &&
            !Personal(effect))
            Draw(actor, *effect, -1.f, playing);
    }
    return true;
}
} // namespace Coop::Native
