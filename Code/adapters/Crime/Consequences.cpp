#include <Crime.h>
#include <Forms/TESFaction.h>
#include <PlayerCharacter.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <TES.h>
#include <VersionDb.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Crime/Justice.h>
#include <adapters/Saves/Progress.h>
#include <cstddef>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
// 40659 -> 37511 is synchronous. Training and other gold transfers take the ordinary path.
thread_local uint32_t* s_price{};
thread_local bool s_confiscating{};
} // namespace

uint32_t Justice::CrimeGold(Actor* apActor, TESFaction* apFaction, Engine::SignatureOf<37379>* apReal) const
{
    if (Copy(apActor) && PlayerCharacter::Get())
    {
        ENGINE_FUNCTION(get, 40641);
        return get(PlayerCharacter::Get(), apFaction);
    }
    return apReal(apActor, apFaction);
}

bool Justice::Known(ProcessLists* apProcesses, TESObjectREFR* apVictim, TESObjectREFR* apCriminal, Actor* apWitness,
                    uint32_t aType, int32_t aUnknown, int32_t aDay, Engine::SignatureOf<41354>* apReal) const
{
    if (apCriminal && apCriminal->formType == FormType::Character && Copy(static_cast<Actor*>(apCriminal)))
        apCriminal = PlayerCharacter::Get();
    return apReal(apProcesses, apVictim, apCriminal, apWitness, aType, aUnknown, aDay);
}

void Justice::Report(Actor* apActor, CrimeEngine::Crime* apCrime, Engine::SignatureOf<37679>* apReal) const
{
    const auto world = m_world.load();
    apReal(apActor, apCrime);
    if (!world || !world->host || !m_canAct() || !apCrime || !apCrime->Faction || !(apCrime->Bounty & 0xffff))
        return;
    const Reference criminal(apCrime->Criminal);
    if (criminal.Get() && criminal.Get() == PlayerCharacter::Get() && !apCrime->Faction->IsTemporary())
        world->input->Report({apCrime->Faction->formID, apCrime->Bounty & 0xffff});
}

FinePaid Justice::FightingParty(TESFaction* apFaction) const
{
    // Either Skyrim's own settlement or stopping one player's combat can erase the
    // other targets. Capture lives first so Combat can retire every matching grudge.
    FinePaid result;
    const auto actors = m_combat.Actors();
    if (!actors)
        return result;
    for (const auto& [id, row] : actors->actors)
    {
        if (row.Player())
            continue;
        const auto ref = actors->Resolve(row.life);
        auto* actor = ref.Get();
        if (!actor || actor->GetCrimeFaction() != apFaction)
            continue;
        const auto* target = actors->Find(actor->GetCombatTarget());
        if (target && target->Player())
            result.fighters.push_back(row.life);
    }
    return result;
}

void Justice::StopFighting() const
{
    auto* lists = ProcessLists::Get();
    const auto actors = m_combat.Actors();
    if (!lists || !actors)
        return;
    ENGINE_FUNCTION(reset, 37668);
    for (const auto& [id, row] : actors->actors)
    {
        if (!row.Player())
            continue;
        const auto ref = actors->Resolve(row.life);
        auto* actor = ref.Get();
        if (!actor)
            continue;
        if (row.side == CombatSide::OtherPlayer)
            lists->StopCombatAndAlarmOnActor(actor, false);
        reset(actor, true);
    }
}

bool Justice::Payment(TESObjectREFR* apFrom, TESObjectREFR* apTo, uint32_t aCost, const void* apCaller)
{
    if (!s_price || apTo || apFrom != PlayerCharacter::Get())
        return false;
    // Other native payments can nest inside a fine. Only the verified call in PayFine settles this one.
    static const VersionDbPtr<uint8_t> fine(40659);
    const auto* start = fine.Get();
    if (!SkyrimRuntime::FinePaymentReturn || !start || apCaller != start + SkyrimRuntime::FinePaymentReturn)
        return false;
    *s_price = aCost;
    s_price = nullptr;
    return true;
}

void Justice::Fine(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTravel, bool aStolen,
                   Engine::SignatureOf<40659>* apReal) const
{
    const auto world = m_world.load();
    if (!world || apPlayer != PlayerCharacter::Get())
        return apReal(apPlayer, apFaction, aTravel, aStolen);
    // All accepted guard choices, including guests', run in the host dialogue.
    if (!world->host || !m_canAct() || !apFaction)
        return;
    auto result = FightingParty(apFaction);
    {
        const ScopedSet bill(s_price, &result.gold);
        const ScopedSet evidence(s_confiscating, true);
        apReal(apPlayer, apFaction, aTravel, aStolen);
    }
    StopFighting();
    world->input->Paid(std::move(result));
}

uintptr_t Justice::Prison(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTake, bool aFlag,
                          Engine::SignatureOf<40655>* apReal) const
{
    const auto world = m_world.load();
    if (!world || apPlayer != PlayerCharacter::Get())
        return apReal(apPlayer, apFaction, aTake, aFlag);
    if (!world->host || !m_canAct() || !apFaction)
        return 0;
    auto fighters = FightingParty(apFaction);
    const ScopedSet evidence(s_confiscating, true);
    const auto result = apReal(apPlayer, apFaction, aTake, aFlag);
    // Synchronized animation can defer the entire operation to a later 40655.
    const auto* jailed = reinterpret_cast<CrimeEngine::Player*>(apPlayer);
    if (jailed->JailFaction == apFaction && jailed->JailSentence > 0)
    {
        StopFighting();
        world->input->Paid(std::move(fighters));
    }
    return result;
}

uintptr_t Justice::Seize(ExtraContainerChanges::Data* apItems, TESObjectREFR* apFrom, TESObjectREFR* apTo,
                         TESForm* apOwner, bool aAll, bool aShow, Engine::SignatureOf<16120>* apReal) const
{
    const auto world = m_world.load();
    const auto recipient = Recipient(apFrom, false);
    if (recipient == WarningTarget::Departed)
        return 0;
    auto* thief = recipient == WarningTarget::Thief ? WarnedThief() : nullptr;
    if (world && (thief || (s_confiscating && apFrom == PlayerCharacter::Get())))
    {
        if (!world->host || !m_canAct())
            return 0;
        if (apTo && (!thief || apOwner))
        {
            Confiscation order;
            if (thief)
            {
                order.thief = Body(thief, true);
                if (order.thief == ActorLife{})
                    return 0;
                order.owner = ItemId{apOwner->formID};
            }
            auto& target = order.destination;
            target.form = apTo->formID;
            target.handle = apTo->GetHandle().handle.iBits;
            if (auto* actor = Cast<Actor>(apTo))
            {
                const auto body = Body(actor, false);
                target.id = {body.actor, body.life};
            }
            else if (!apTo->IsTemporary())
                target.id.object = SubjectId{target.form};
            if (target.id.object != SubjectId{})
                world->input->Confiscate(order);
        }
        if (thief)
            return 0;
    }
    return apItems ? apReal(apItems, apFrom, apTo, apOwner, aAll, aShow) : 0;
}

void Justice::FailedDeposit(const HolderTarget& aTarget, const Quantity& aDue)
{
    spdlog::warn("Evidence deposit failed #{} for {} x {:X} into {:X}", ++m_failedDeposits, aDue.count,
                 static_cast<uint64_t>(aDue.item.base), aTarget.form);
}

bool Justice::Sentence(int32_t aBounty) const
{
    const auto world = m_world.load();
    if (!world)
        return true;
    if (!world->host || !m_canAct())
        return false;
    if (aBounty > 0)
    {
        // 0x14078E5A0 reads only the bounty setting and the supplied XP floats.
        // Count losses even if the host has no XP left (docs/re/systems/rewrite-crime.md).
        Skills probe{};
        static_assert(offsetof(Skills, skills) + offsetof(Skills::SkillData, xp) == 0xc);
        for (auto& skill : probe.skills)
            skill.xp = 1;
        auto* skills = &probe;
        m_serve(&skills, aBounty);
        uint32_t lost{};
        for (const auto& skill : probe.skills)
            if (skill.xp == 0)
                ++lost;
        world->input->Served({aBounty, lost});
        SignalProgress();
    }
    return true;
}

bool Justice::LoseProgress(int32_t aBounty)
{
    auto* player = PlayerCharacter::Get();
    if (!m_canAct() || !player || player->IsStillLoading() || player->IsDeleted() || !player->pSkills ||
        !*player->pSkills)
        return false;
    m_serve(player->pSkills, aBounty);
    SignalProgress();
    return true;
}
} // namespace Coop::Native
