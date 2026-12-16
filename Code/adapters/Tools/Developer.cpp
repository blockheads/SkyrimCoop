#include <AI/AIProcess.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <Interface/ConsoleLines.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Tools/Developer.h>
#include <atomic>
#include <cmath>
#include <vector>

namespace Coop::Native
{
namespace
{
constexpr uint8_t kVanilla = 0xff;
std::atomic<uint8_t> s_chance{kVanilla};
} // namespace

void Developer::Console(const std::string& aLine)
{
    ConsoleLines::Execute(aLine.c_str());
}

bool Developer::GodMode() const
{
    ENGINE_FUNCTION(read, 40501);
    return read();
}

void Developer::GodMode(bool aOn)
{
    ENGINE_FUNCTION(set, 40500);
    set(aOn);
}

void Developer::KillMoveChance(std::optional<uint8_t> aPercent)
{
    s_chance.store(aPercent.value_or(kVanilla), std::memory_order_relaxed);
}

std::optional<uint8_t> Developer::Chance()
{
    const auto chance = s_chance.load(std::memory_order_relaxed);
    return chance == kVanilla ? std::nullopt : std::optional(chance);
}

// The checks WouldAttackKill (38559) makes before testing damage.
std::optional<KillMoveFacts> Developer::ReadKill(void* apSubject, void* apTarget)
{
    auto* attacker = Cast<Actor>(static_cast<TESForm*>(apSubject));
    auto* victim = Cast<Actor>(static_cast<TESForm*>(apTarget));
    if (!attacker || !victim)
        return {};
    ENGINE_FUNCTION(dead, 37483);
    ENGINE_FUNCTION(inCombat, 39996);
    KillMoveFacts facts{.dead = dead(victim, false)};
    if (facts.ReadPermission())
        facts.allowed = victim->CanBeKilledBy(attacker);
    if (facts.ReadCombat())
    {
        auto* process = attacker->currentProcess;
        facts.inCombat = process && inCombat(process);
        if (facts.inCombat)
            facts.engaging = attacker->EngagingInCombat();
    }
    return facts;
}

void Developer::KillHostiles()
{
    auto* lists = ProcessLists::Get();
    auto* player = PlayerCharacter::Get();
    if (!lists || !player)
        return;
    // A death can invalidate the whole list. Pin a live actor again for each call.
    const auto& high = lists->highActorHandleArray;
    std::vector<uint32_t> handles;
    handles.reserve(high.length);
    for (uint32_t i = 0; i < high.length; ++i)
        handles.push_back(high[i]);
    for (const auto handle : handles)
    {
        const Reference ref(handle, nullptr, 0);
        auto* actor = ref.Get();
        if (!actor)
            continue;
        HostileFacts facts{actor == player, m_copies.Owns(actor), actor->IsDead()};
        if (facts.ReadHostility())
            facts.hostile = actor->IsHostileToActor(player);
        if (!facts.EndDeferredKill())
            continue;
        actor->EndDeferredKill();
        const bool deleted = actor->IsDeleted();
        if (HostileFacts::Finish(deleted, !deleted && actor->IsDead()))
            actor->KillImpl(nullptr, 100.f, true, true);
    }
}

uint32_t Developer::ReferenceId(const ActorKey* apCopy)
{
    if (!apCopy)
        return 0x14;
    const auto ref = m_copies.Resolve(*apCopy);
    return ref.Get() ? ref.Get()->formID : 0;
}

void Developer::Horses(const ActorKey* apCopy, const HorseOrder& aOrder)
{
    auto* manager = ModManager::Get();
    auto* base = Cast<TESBoundObject>(TESForm::GetById(aOrder.base));
    const auto* faction = Cast<TESFaction>(TESForm::GetById(aOrder.faction));
    auto* owner = TESForm::GetById(aOrder.owner);
    if (!manager || !base || !faction || !owner)
        return;
    ENGINE_FUNCTION(create, 13723);
    for (uint32_t i = 0; i < aOrder.count; ++i)
    {
        const auto ref = apCopy ? m_copies.Resolve(*apCopy) : Reference(ActorSource{});
        auto* at = ref.Get();
        if (!at || !at->GetParentCellEx())
            return;
        auto position = at->position;
        auto rotation = at->rotation;
        const float distance = aOrder.firstOffset + aOrder.spacing * static_cast<float>(i);
        position.x += std::cos(rotation.z) * distance;
        position.y -= std::sin(rotation.z) * distance;
        uint32_t handle{}, noRoom{};
        create(manager, handle, base, &position, &rotation, at->GetParentCellEx(), at->GetWorldSpace(), nullptr, 0,
               reinterpret_cast<uintptr_t>(&noRoom), 0, 1);
        const Reference horse(handle, nullptr, 0);
        if (auto* actor = horse.Get())
        {
            // Same ownership as the stable sale in TIF__00068CF4.
            actor->SetFactionRank(faction, aOrder.rank);
            if (!actor->IsDeleted())
                actor->SetOwner(owner);
        }
    }
}
} // namespace Coop::Native
