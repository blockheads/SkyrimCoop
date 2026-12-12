#include <Forms/EffectSetting.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/SpellItem.h>
#include <Magic/EffectItem.h>
#include <RTTI.h>
#include <Utils.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Magic/Spells.h>

namespace Coop::Native
{
Spells::Snapshot Spells::Read() const
{
    if (!m_active.load(std::memory_order_acquire))
        return {};
    auto view = m_jobs.Read();
    return view && view->input ? view : nullptr;
}
void Spells::Publish(std::shared_ptr<MagicCallbacks> aInput, WorldId aWorld, bool aGuest,
                     std::shared_ptr<const SpellBook> aCopies)
{
    if (m_input && m_input != aInput)
        return;
    if (!m_input)
    {
        m_input = aInput;
        m_active.store(true, std::memory_order_release);
    }
    if (!m_canAct())
        return;
    const auto actors = m_combat.Actors();
    const auto previous = m_jobs.Read();
    if (!actors || actors->world != aWorld || !previous)
        return;
    if (previous->actors == actors && previous->copies == aCopies)
        return;
    m_jobs.Publish(std::make_shared<View>(View{std::move(aInput), actors, aCopies, aGuest}));
}
void Spells::DetachJobs()
{
    if (m_active.exchange(false))
        m_jobs.Detach();
}
void Spells::Clear(const MagicCallbacks& aInput, bool)
{
    if (m_input && m_input.get() != &aInput)
        return;
    DetachJobs();
    m_input.reset();
    m_jobs.Reset();
}
bool Spells::Guest() const
{
    const auto view = Read();
    return view && view->guest;
}
SpellSide Spells::Side(const View& aView, const Actor* apActor) const
{
    if (!apActor)
        return SpellSide::World;
    const auto* body = aView.actors->Find(apActor);
    if (!body)
        return m_copies.Mode(apActor) == ActorMode::Local ? SpellSide::Npc : SpellSide::Hidden;
    switch (body->side)
    {
    case CombatSide::Here:
        return SpellSide::Player;
    case CombatSide::OtherPlayer:
        return SpellSide::OtherPlayer;
    case CombatSide::NpcCopy:
        return SpellSide::NpcCopy;
    default:
        return SpellSide::Npc;
    }
}
bool Spells::Personal(const EffectSetting* apEffect)
{
    if (!apEffect)
        return false;
    if (apEffect->eArchetype == EffectArchetypes::kNightEye || apEffect->eArchetype == EffectArchetypes::kDetectLife)
        return true;
    if (!apEffect->keywordForm.count)
        return false;
    auto* night = ::Cast<BGSKeyword>(TESForm::GetById(0xad7c6));
    return night && EngineVirtual(apEffect->keywordForm).Contains(night);
}
bool Spells::Channel(MagicItem* apSpell)
{
    if (!apSpell)
        return false;
    if (const auto* spell = ::Cast<SpellItem>(apSpell))
        return spell->eCastingType == MagicSystem::CONCENTRATION;
    const auto* staff = ::Cast<EnchantmentItem>(apSpell);
    return staff && staff->eCastingType == MagicSystem::CONCENTRATION;
}
namespace
{
CastFacts Facts(MagicItem& aSpell, bool aChannel, bool aPersonal)
{
    return {aChannel, aSpell.IsWardSpell(), aSpell.IsInvisibilitySpell(), aSpell.IsHealingSpell(), aPersonal};
}
bool Matches(Actor* apActor, const HandCast& aCast)
{
    const auto* caster = apActor && aCast.hand < 4 ? apActor->casters[aCast.hand] : nullptr;
    return caster && caster->pCurrentSpell && caster->pCurrentSpell->formID == aCast.spell;
}
} // namespace
void Spells::Free(ActorMagicCaster* apCaster) const
{
    if (m_active.load(std::memory_order_relaxed) && apCaster->pCasterActor &&
        m_copies.Mode(apCaster->pCasterActor) == ActorMode::Copy)
        apCaster->uiFlags |= ActorMagicCaster::kSkipCheckCast;
}
bool Spells::Start(ActorMagicCaster* apCaster, MagicItem* apSpell) const
{
    const auto view = Read();
    if (!view || !apCaster->pCasterActor)
        return true;
    if (m_copies.Mode(apCaster->pCasterActor) != ActorMode::Local)
        return false;
    const auto* source = view->actors->Find(apCaster->pCasterActor);
    auto* spell = apSpell ? apSpell : apCaster->pCurrentSpell;
    if (!source || !spell || !m_canAct())
        return true;
    bool personal = false;
    for (const auto* item : spell->listOfEffects)
        personal |= item && Personal(item->pEffectSetting);
    const auto step = MagicCallbacks::Casting(Facts(*spell, Channel(spell), personal));
    if (step == CastingStep::None)
        return true;
    HandCast cast{source->life, spell->formID, static_cast<uint8_t>(apCaster->eCastingSource),
                  EngineVirtual(*apCaster).GetIsDualCasting(), step == CastingStep::Hold};
    if (apCaster->hDesiredTarget)
    {
        const Reference target(apCaster->hDesiredTarget.handle.iBits);
        if (const auto* body = view->actors->Find(target.Get()))
            cast.target = body->life;
    }
    view->input->Post(cast);
    return true;
}
void Spells::Interrupt(ActorMagicCaster* apCaster) const
{
    Free(apCaster);
    const auto view = Read();
    if (!view || !m_canAct())
        return;
    if (const auto* body = view->actors->Find(apCaster->pCasterActor);
        body && (body->side == CombatSide::Here || body->side == CombatSide::Npc))
        view->input->Post(HandCast{body->life, 0, static_cast<uint8_t>(apCaster->eCastingSource)});
}
SpellResult Spells::Cast(const HandCast& aCast)
{
    const auto view = Read();
    if (!view || !m_canAct() || aCast.hand >= 4)
        return SpellResult::Refused;
    const auto source = view->actors->Resolve(aCast.caster);
    const auto desired = view->actors->Resolve(aCast.target);
    auto* actor = source.Get();
    if (!actor || !actor->GetNiNode() || (aCast.target != ActorLife{} && !desired.Get()))
        return SpellResult::Missing;
    auto* spell = ::Cast<MagicItem>(TESForm::GetById(aCast.spell));
    if (!spell || m_copies.Mode(actor) != ActorMode::Copy || Channel(spell) != aCast.channel)
        return SpellResult::Refused;
    for (const auto* item : spell->listOfEffects)
        if (!item || Personal(item->pEffectSetting))
            return SpellResult::Refused;
    if (MagicCallbacks::Casting(Facts(*spell, aCast.channel, false)) == CastingStep::None)
        return SpellResult::Refused;
    actor->GenerateMagicCasters();
    auto* caster = EngineVirtual(*actor).GetMagicCaster(static_cast<MagicSystem::CastingSource>(aCast.hand));
    if (!caster)
        return SpellResult::Missing;
    if (aCast.hand != MagicSystem::RIGHT_HAND)
        if (auto* right = EngineVirtual(*actor).GetMagicCaster(MagicSystem::RIGHT_HAND))
            EngineVirtual(*right).SetDualCasting(aCast.dual);
    EngineVirtual(*caster).SetDualCasting(aCast.dual);
    EngineVirtual(*caster).CastSpellImmediate(spell, false, desired.Get(), 1.f, false, 0.f);
    if (!aCast.channel && caster->pCurrentSpell == spell)
        if (const auto* item = ::Cast<SpellItem>(spell); item && item->eDelivery == MagicSystem::TARGET_LOCATION)
            caster->FinishCast();
    return SpellResult::Applied;
}
bool Spells::Casting(const HandCast& aCast) const
{
    const auto view = Read();
    if (!view)
        return false;
    const auto source = view->actors->Resolve(aCast.caster);
    return Matches(source.Get(), aCast);
}
void Spells::Stop(const HandCast& aCast)
{
    const auto view = Read();
    if (!view)
        return;
    const auto source = view->actors->Resolve(aCast.caster);
    if (Matches(source.Get(), aCast) && m_copies.Mode(source.Get()) == ActorMode::Copy)
        source.Get()->casters[aCast.hand]->InterruptCast();
}
} // namespace Coop::Native
