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
    const auto view = m_jobs.Pin();
    return view && view->input ? view : nullptr;
}
void Spells::Publish(std::shared_ptr<MagicCallbacks> aInput, WorldId aWorld, bool aGuest,
                     std::shared_ptr<const SpellBook> aCopies)
{
    if (m_input && m_input != aInput)
        return;
    if (!m_input)
    {
        // The manager survives an ordinary disconnect. A load, even in solo,
        // invalidates its local form numbers. Only the frame thread owns the set.
        if (m_forgetEnchantments.exchange(false))
            m_enchantments.clear();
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
void Spells::DetachJobs(bool aReplaced)
{
    if (aReplaced)
        m_forgetEnchantments.store(true);
    if (m_active.exchange(false))
        m_jobs.Detach();
}
void Spells::Clear(const MagicCallbacks& aInput, bool aReplaced)
{
    if (m_input && m_input.get() != &aInput)
        return;
    DetachJobs(aReplaced);
    m_input.reset();
    m_jobs.Reset();
}
bool Spells::BlockSummon() const
{
    const auto view = Read();
    return MagicCallbacks::BlocksSummon(view ? std::optional{view->guest} : std::nullopt);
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
namespace
{
PrivacyFacts Privacy(const EffectSetting& aEffect)
{
    PrivacyFacts facts{aEffect.eArchetype == EffectArchetypes::kNightEye,
                       aEffect.eArchetype == EffectArchetypes::kDetectLife};
    const auto& keywords = aEffect.keywordForm;
    for (uint32_t i = 0; keywords.keywords && i < keywords.count; ++i)
        facts.sightKeyword |= keywords.keywords[i] && keywords.keywords[i]->formID == 0xad7c6;
    return facts;
}
} // namespace
bool Spells::Personal(const EffectSetting* apEffect)
{
    return apEffect && MagicCallbacks::Personal(Privacy(*apEffect));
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
CastingStep Spells::CastStep(MagicItem& aSpell)
{
    std::vector<std::optional<PrivacyFacts>> effects;
    for (const auto* item : aSpell.listOfEffects)
        effects.push_back(item && item->pEffectSetting ? std::optional{Privacy(*item->pEffectSetting)} : std::nullopt);
    return MagicCallbacks::Casting({Channel(&aSpell), aSpell.IsWardSpell(), aSpell.IsInvisibilitySpell()}, effects);
}
namespace
{
bool Matches(Actor* apActor, const HandCast& aCast)
{
    const auto* caster = apActor && aCast.hand < 4 ? apActor->casters[aCast.hand] : nullptr;
    return caster && caster->pCurrentSpell && caster->pCurrentSpell->formID == aCast.spell;
}
} // namespace
void Spells::Free(ActorMagicCaster* apCaster) const
{
    if (m_active.load(std::memory_order_relaxed) && apCaster->pCasterActor &&
        MagicCallbacks::SkipsCastCheck(m_copies.Mode(apCaster->pCasterActor)))
        apCaster->uiFlags |= ActorMagicCaster::kSkipCheckCast;
}
bool Spells::Start(ActorMagicCaster* apCaster, MagicItem* apSpell) const
{
    const auto view = Read();
    if (!view || !m_canAct() || !apCaster->pCasterActor)
        return true;
    if (!MagicCallbacks::MayStartCast(m_copies.Mode(apCaster->pCasterActor)))
        return false;
    const auto* source = view->actors->Find(apCaster->pCasterActor);
    auto* spell = apSpell ? apSpell : apCaster->pCurrentSpell;
    if (!source || !spell)
        return true;
    const auto step = CastStep(*spell);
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
        body && MagicCallbacks::ReportsInterrupt(Side(*view, apCaster->pCasterActor)))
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
    if (!spell || m_copies.Mode(actor) != ActorMode::Copy ||
        CastStep(*spell) != (aCast.channel ? CastingStep::Hold : CastingStep::Once))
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
    const ImmediateCast issued{aCast.channel, caster->pCurrentSpell == spell};
    if (issued.ReadDelivery())
    {
        const auto* item = ::Cast<SpellItem>(spell);
        if (issued.Finish(item && item->eDelivery == MagicSystem::TARGET_LOCATION))
            caster->FinishCast();
    }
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
