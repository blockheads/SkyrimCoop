#include <Crime.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Misc.h>
#include <Memory.h>
#include <PlayerCharacter.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <TES.h>
#include <Utils.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Crime/Justice.h>
#include <algorithm>
#include <format>

namespace Coop::Native
{
namespace
{
thread_local bool s_applying{};

bool PlayerEnemy(const TESFaction* aFaction) noexcept
{
    // TESFaction flags +0x58, kPlayerIsEnemy (24504/24505, 1.7.104).
    return aFaction && (reinterpret_cast<const CrimeEngine::Faction*>(aFaction)->Flags & 8);
}

std::span<TESFaction* const> CrimeFactions() noexcept
{
    const auto* data = ModManager::Get();
    if (!data)
        return {};
    // TESDataHandler's form arrays: +0x10 + form type (FACT=11) * 0x18.
    const auto& factions = reinterpret_cast<const CrimeEngine::DataHandler*>(data)->Factions;
    return {factions.data, factions.length};
}

using NativeGold = CrimeEngine::Gold;

CrimeEngine::GoldMap& Gold(PlayerCharacter* aPlayer) noexcept
{
    return reinterpret_cast<CrimeEngine::Player*>(aPlayer)->Bounty;
}

NativeGold* FindGold(PlayerCharacter* aPlayer, const TESFaction* aFaction) noexcept
{
    const auto& map = Gold(aPlayer);
    if (!map.Entries)
        return nullptr;
    for (uint32_t i = 0; i < map.Capacity; ++i)
        if (map.Entries[i].Next && map.Entries[i].Faction == aFaction)
            return &map.Entries[i].Value;
    return nullptr;
}

void UpdateGuestTrespass(Actor* aActor)
{
    // The NPC-safe part of 37578. Never run PlayerCharacter's 42676 on an NPC.
    ENGINE_FUNCTION(owner, 18905);
    ENGINE_FUNCTION(extra, 11723);
    ENGINE_FUNCTION(clear, 11942);
    ENGINE_FUNCTION(create, 42678);
    ENGINE_FUNCTION(add, 11635);
    static const VersionDbPtr<uint32_t> warningTime(371115);
    TESObjectCELL* cell = aActor->GetParentCellEx();
    const auto mark = CrimeCallbacks::Trespass(cell != nullptr, cell && cell->IsTrespassing(PlayerCharacter::Get()),
                                               extra(&aActor->extraData) != nullptr);
    if (mark == TrespassMark::Clear)
    {
        aActor->flags2 &= ~SkyrimRuntime::Trespassing;
        clear(&aActor->extraData);
        return;
    }
    aActor->flags2 |= SkyrimRuntime::Trespassing;
    if (mark == TrespassMark::Warn)
        if (void* memory = Memory::Allocate(256))
            add(&aActor->extraData, create(memory, aActor, owner(cell), *warningTime.Get()));
}
} // namespace

void Justice::Listen(bool aEnable)
{
    if constexpr (SkyrimRuntime::CrimeSites)
    {
        // All three gold writers dispatch through this accessor after updating the player's map.
        using Events = EventDispatcher<CrimeGoldEvent>*();
        const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        auto* events = reinterpret_cast<Events*>(image + SkyrimRuntime::CrimeGoldEvents)();
        if (aEnable)
            events->RegisterSink(this);
        else
            events->UnRegisterSink(this);
    }
}

BSTEventResult Justice::OnEvent(const CrimeGoldEvent*, const EventDispatcher<CrimeGoldEvent>*)
{
    Changed();
    return BSTEventResult::kOk;
}

void Justice::Changed() const
{
    if (s_applying)
        return;
    if (const auto world = m_world.load())
        world->input->Changed();
}

bool Justice::Enemy(TESFaction* apFaction, Engine::SignatureOf<24504>* apReal) const
{
    const bool was = PlayerEnemy(apFaction);
    const bool current = apReal(apFaction);
    if (was && !current)
        Changed();
    return current;
}

PartyCrime Justice::Read() const
{
    PartyCrime result;
    if (auto* player = PlayerCharacter::Get())
    {
        result.warnings = reinterpret_cast<CrimeEngine::Player*>(player)->TheftWarnings;
        const auto& map = Gold(player);
        if (map.Entries)
            for (uint32_t i = 0; i < map.Capacity; ++i)
            {
                const auto& entry = map.Entries[i];
                const auto& value = entry.Value;
                if (entry.Next && entry.Faction && !entry.Faction->IsTemporary() &&
                    (value.Violent || value.NonViolent || value.NonViolentInfamy || value.ViolentInfamy ||
                     PlayerEnemy(entry.Faction)))
                    result.holds.push_back({entry.Faction->formID, value.Violent, value.NonViolent,
                                            value.NonViolentInfamy, value.ViolentInfamy, PlayerEnemy(entry.Faction)});
            }
        for (auto* faction : CrimeFactions())
            if (PlayerEnemy(faction) && !faction->IsTemporary() && !FindGold(player, faction))
                result.holds.push_back({faction->formID, 0, 0, 0, 0, true});
    }
    std::ranges::sort(result.holds, {}, &HoldCrime::faction);
    return result;
}

void Justice::Apply(const PartyCrime& aPrevious, const PartyCrime& aCurrent)
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return;
    const ScopedSet applying(s_applying, true);
    reinterpret_cast<CrimeEngine::Player*>(player)->TheftWarnings = aCurrent.warnings;
    using Set = void(PlayerCharacter*, TESFaction*, bool, uint32_t);
    const auto set = reinterpret_cast<Set**>(*reinterpret_cast<uintptr_t**>(player))[SkyrimRuntime::SetCrimeGoldSlot];
    const auto apply = [&](const HoldCrime& aRow) {
        auto* faction = Cast<TESFaction>(TESForm::GetById(aRow.faction));
        if (!faction)
            return;
        auto* value = FindGold(player, faction);
        if ((value && value->Violent != aRow.violent) ||
            (!value && (aRow.violent || aRow.violentInfamy || aRow.nonViolentInfamy)))
            set(player, faction, true, aRow.violent);
        value = FindGold(player, faction);
        if ((value ? value->NonViolent : 0) != aRow.nonViolent)
            set(player, faction, false, aRow.nonViolent);
        if (auto* current = FindGold(player, faction))
        {
            current->NonViolentInfamy = aRow.nonViolentInfamy;
            current->ViolentInfamy = aRow.violentInfamy;
        }
        if (PlayerEnemy(faction) != aRow.enemy)
            faction->SetPlayerEnemy(aRow.enemy);
    };
    for (const auto& before : aPrevious.holds)
        if (std::ranges::find(aCurrent.holds, before.faction, &HoldCrime::faction) == aCurrent.holds.end())
            apply({before.faction});
    for (const auto& row : aCurrent.holds)
        apply(row);
}

void Justice::Show(BountyLine aLine)
{
    static const VersionDbPtr<Setting> setting(378208);
    const auto* faction = Cast<TESFaction>(TESForm::GetById(aLine.faction));
    const auto* name = faction ? faction->GetName() : nullptr;
    if (name && setting.Get() && setting->data && aLine.gold)
        Utils::ShowHudMessage(std::format("{} {} {}", aLine.gold, reinterpret_cast<const char*>(setting->data), name));
}

void Justice::Maintain(ActorLife aCopy, bool aChanged, bool aDetect)
{
    const auto world = m_world.load();
    const auto actors = m_combat.Actors();
    auto* player = PlayerCharacter::Get();
    if (!player || !world || !actors || !m_canAct())
        return;
    const auto ref = actors->Resolve(aCopy);
    auto* actor = ref.Get();
    if (!actor || !Copy(actor))
        return;
    ENGINE_FUNCTION(reset, 37668);
    const auto plan = CrimeCallbacks::Upkeep((actor->flags2 & SkyrimRuntime::AttackOnSight) != 0,
                                             (player->flags2 & SkyrimRuntime::AttackOnSight) != 0, aChanged, aDetect,
                                             actor->currentProcess != nullptr);
    if (plan.copyAttack)
        actor->flags2 =
            (actor->flags2 & ~SkyrimRuntime::AttackOnSight) | (player->flags2 & SkyrimRuntime::AttackOnSight);
    if (plan.reset)
        reset(actor, true);
    if (plan.detect)
    {
        UpdateGuestTrespass(actor);
        if (auto* lists = ProcessLists::Get())
        {
            uint32_t seen{};
            lists->RequestHighestDetectionLevelAgainstActor(actor, seen);
        }
    }
}

bool Justice::Grudge(Actor* apWitness, Actor* apTarget) const
{
    // Nearly every reaction in the game concerns no copy at all.
    if (!apWitness || !apTarget || !m_combat.Copy(apTarget))
        return false;
    const auto world = m_world.load();
    if (!world || !CrimeCallbacks::MayHoldGrudge({world->host, m_canAct(), Copy(apTarget),
                                                  Copy(apWitness) || apWitness == PlayerCharacter::Get()}))
        return false;
    ENGINE_FUNCTION(crimes, 11726);
    const auto* found = crimes(&apWitness->extraData);
    const bool enemy = PlayerEnemy(apWitness->GetCrimeFaction());
    const bool victim = found && (found->entry.data || found->entry.next);
    const bool angry = apWitness->IsAngryWithPlayer();
    if (CrimeCallbacks::Grudge(enemy, victim, angry, false))
        return true;
    auto* lists = ProcessLists::Get();
    auto* player = PlayerCharacter::Get();
    for (uint32_t type = 0; lists && player && type < CrimeEngine::cCrimeTypes; ++type)
        if (CrimeCallbacks::Grudge(enemy, victim, angry, lists->HasKnownCrime(nullptr, player, apWitness, type, 0, -1)))
            return true;
    return false;
}
} // namespace Coop::Native
