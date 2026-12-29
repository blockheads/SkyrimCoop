#include <AI/AIProcess.h>
#include <BSCore/LockOrder.h>
#include <Crime.h>
#include <Forms/TESFaction.h>
#include <Forms/TESPackage.h>
#include <Interface/Menus/LockpickingMenu.h>
#include <Memory.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Crime/Justice.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>

namespace Coop::Native
{
namespace
{
// These references are pinned by the enclosing native operation. No pointer escapes to a later job.
thread_local Actor* s_doer{};
thread_local Actor* s_warned{};
thread_local bool s_missingThief{};
thread_local Actor* s_seen{};

int32_t StealValue(TESObjectREFR* apRef, const Quantity& aStack)
{
    const StackBase resolved(aStack.item, apRef);
    auto* base = resolved.Get();
    if (!base || aStack.count <= 0)
        return 0;
    auto* list = MakeStackList(aStack.item, std::min<int32_t>(aStack.count, INT16_MAX));
    if (!list)
        return 0;
    GameList<ExtraDataList> node{};
    node.entry = {list, nullptr};
    ExtraContainerChanges::Entry entry{base, &node, aStack.count, {}};
    ENGINE_FUNCTION(value, 16045);
    const auto total = value(apRef, &entry, aStack.count, true);
    ENGINE_FUNCTION(destroy, 11573);
    destroy(list, true);
    Memory::Free(list);
    return total <= INT32_MAX ? static_cast<int32_t>(std::max(1u, total)) : 0;
}
} // namespace

void Justice::Publish(std::shared_ptr<CrimeCallbacks> aInput, const CopyView& aView)
{
    if (m_bound)
        return;
    m_bound = std::move(aInput);
    auto world = std::make_shared<CrimeWorld>();
    world->input = m_bound;
    world->host = aView.host == aView.here;
    m_world.store(std::move(world));
    Listen(true);
}
void Justice::Clear(const CrimeCallbacks& aInput)
{
    if (m_bound.get() != &aInput)
        return;
    Detach();
    Listen(false);
    m_bound.reset();
}
void Justice::Detach()
{
    m_world.store(nullptr);
}

ActorLife Justice::Body(const Actor* apActor, bool aPlayer) const
{
    const auto actors = m_combat.Actors();
    const auto* row = actors ? actors->Find(apActor) : nullptr;
    return row && row->Player() == aPlayer ? row->life : ActorLife{};
}

bool Justice::Copy(const Actor* apActor) const
{
    const auto actors = m_combat.Actors();
    const auto* row = actors ? actors->Find(apActor) : nullptr;
    return row && row->side == CombatSide::OtherPlayer;
}

void Justice::Steal(const Theft& aDeed)
{
    const auto actors = m_combat.Actors();
    auto* player = PlayerCharacter::Get();
    if (!actors || !player || !m_canAct())
        return;
    const auto thief = actors->Resolve(aDeed.player);
    auto* actor = thief.Get();
    if (!actor || !actor->currentProcess || (actor != player && !Copy(actor)))
        return;
    auto* target = aDeed.container ? Cast<TESObjectREFR>(TESForm::GetById(aDeed.container->form))
                                   : ResolvePlacedItem(aDeed.object);
    if (!target || target->IsDeleted() || !target->GetParentCellEx())
        return;
    const bool same = target->GetParentCellEx() == actor->GetParentCellEx();
    const ScopedSet scope(s_doer, actor);
    ENGINE_FUNCTION(steal, 37422);
    if (aDeed.container)
    {
        if (target->GetHandle().handle.iBits != aDeed.container->handle || !same)
            return;
        const auto total = StealValue(target, aDeed.stack);
        // ContainerAlarm already fell back to the container for an unowned list.
        // Its explicit owner takes precedence over the holder's.
        const auto id = aDeed.stack.item.owner;
        auto* owner = id < ItemId{0xff000000} ? TESForm::GetById(static_cast<uint32_t>(id)) : nullptr;
        if (total && owner)
            steal(player, target, nullptr, 0, total, owner, true);
        return;
    }

    auto* owner = target->ResolvedOwner();
    if (!owner || !target->baseForm || ItemId{target->baseForm->formID} != aDeed.stack.item.base)
        return;
    const bool created = !target->GetDefiningFile() && !(target->formFlags & 1u) &&
                         !target->extraData.Contains(static_cast<ExtraDataType>(2));
    uint32_t handle{};
    if (created && ProcessLists::Get())
    {
        ENGINE_FUNCTION(find, 41382);
        find(ProcessLists::Get(), &handle, target);
    }
    const auto found = handle ? Reference(handle) : Reference{};
    auto* keeper = found.Get();
    const bool loaded = keeper && keeper->currentProcess && keeper != player && !Copy(keeper);
    const auto alarm =
        CrimeCallbacks::TheftAlarm({target->formID, ItemId{owner->formID}}, created, same, loaded ? keeper->formID : 0);
    if (alarm)
        steal(player, alarm->form == target->formID ? target : keeper, target->baseForm, aDeed.stack.count, 0, owner,
              true);
}

void Justice::StealAlarm(Actor* apActor, TESObjectREFR* apRef, TESForm* apItem, int32_t aCount, int32_t aTotal,
                         TESForm* apOwner, bool aWarn, Engine::SignatureOf<37422>* apReal) const
{
    const auto world = m_world.load();
    if (world)
    {
        if (Copy(apActor))
            return;
        if (apActor == PlayerCharacter::Get())
        {
            // A container menu's accumulated value is speculative. Only credited lists raise that alarm.
            if (!m_canAct() || (!apItem && aTotal > 0 && !s_doer))
                return;
            if (!world->host)
                return; // The accepted pickup carries the taking player's permission.
            const ScopedSet scope(s_doer, s_doer ? s_doer : apActor);
            apReal(apActor, apRef, apItem, aCount, aTotal, apOwner, aWarn);
            // A warning advances the player's counter without writing any faction's gold.
            world->input->Changed();
            return;
        }
    }
    apReal(apActor, apRef, apItem, aCount, aTotal, apOwner, aWarn);
}

void Justice::CaughtPicking(PlayerCharacter* apPlayer, TESObjectREFR* apVictim, TESForm* apItem, int32_t aCount,
                            Engine::SignatureOf<37423>* apReal) const
{
    const auto world = m_world.load();
    if (!world || apPlayer != PlayerCharacter::Get())
        return apReal(apPlayer, apVictim, apItem, aCount);
    if (!m_canAct())
        return;
    auto* target = Cast<Actor>(apVictim);
    if (!target || Copy(target) || target == apPlayer)
        return;
    if (!world->host)
    {
        world->input->Alarm({.player = Body(apPlayer, true), .victim = Body(target, false)});
        return;
    }
    const ScopedSet<Actor*> scope(s_doer, s_doer ? s_doer : apPlayer);
    apReal(apPlayer, apVictim, apItem, aCount);
}

void Justice::Pickpocket(ActorLife aPlayer, ActorLife aVictim)
{
    const auto actors = m_combat.Actors();
    auto* player = PlayerCharacter::Get();
    if (!actors || !player || !m_canAct())
        return;
    const auto thief = actors->Resolve(aPlayer);
    const auto victim = actors->Resolve(aVictim);
    if (!thief.Get() || !victim.Get() || !thief.Get()->GetParentCellEx() ||
        thief.Get()->GetParentCellEx() != victim.Get()->GetParentCellEx())
        return;
    const ScopedSet scope(s_doer, thief.Get());
    ENGINE_FUNCTION(alarm, 37423);
    alarm(player, victim.Get(), nullptr, 0);
}

uintptr_t Justice::OpenLock(TESObjectREFR* apRef, Engine::SignatureOf<51959>* apReal) const
{
    if (const auto world = m_world.load(); world && !world->host && m_canAct())
        ++world->opening;
    return apReal(apRef);
}

bool Justice::LockCrime(void* apMenu, Engine::SignatureOf<51981>* apReal) const
{
    const auto world = m_world.load();
    if (!world)
        return apReal(apMenu);
    auto* player = PlayerCharacter::Get();
    if (!player || !m_canAct())
        return false;
    if (world->host)
    {
        const ScopedSet<Actor*> scope(s_doer, s_doer ? s_doer : player);
        return apReal(apMenu);
    }
    const auto opening = world->opening.load();
    if (!opening)
        return false;
    if (world->caught.load() == opening)
    {
        static_cast<CrimeEngine::LockpickMenu*>(apMenu)->Reported = true;
        return true;
    }
    if (auto* target = LockpickingMenu::Target(); target && !target->IsTemporary())
        world->input->Alarm({.player = Body(player, true), .lock = target->formID, .opening = opening});
    return false;
}

bool Justice::TryLock(ActorLife aPlayer, uint32_t aLock)
{
    const auto actors = m_combat.Actors();
    auto* player = PlayerCharacter::Get();
    if (!actors || !player || !m_canAct())
        return false;
    const auto thief = actors->Resolve(aPlayer);
    auto* target = Cast<TESObjectREFR>(TESForm::GetById(aLock));
    if (!target || target->IsDeleted() || target->formType != FormType::Reference || !thief.Get() ||
        !target->GetParentCellEx() || target->GetParentCellEx() != thief.Get()->GetParentCellEx() ||
        !ProcessLists::Get())
        return false;
    const ScopedSet scope(s_doer, thief.Get());
    const ScopedSet active(LockpickingMenu::Target(), target);
    CrimeEngine::LockpickMenu menu;
    ENGINE_FUNCTION(check, 51981);
    return check(&menu);
}

void Justice::Caught(uint32_t aOpening)
{
    if (const auto world = m_world.load(); world && world->opening == aOpening)
        world->caught = aOpening;
}

Accusation Justice::Accuse(Actor* apVictim, Actor* apAttacker, Actor* apPlayer) const
{
    const auto world = m_world.load();
    if (!world)
        return Accusation::Native;
    if (!m_canAct())
        return Accusation::Ignore;
    return CrimeCallbacks::Violence(world->host, apPlayer && (apAttacker == apPlayer || Copy(apAttacker)),
                                    apVictim == apPlayer || Copy(apVictim));
}

void Justice::Assault(Actor* apVictim, Actor* apAttacker, bool aHostile, uint32_t aValue,
                      Engine::SignatureOf<37425>* apReal) const
{
    auto* player = PlayerCharacter::Get();
    const auto route = Accuse(apVictim, apAttacker, player);
    if (route == Accusation::Native)
        return apReal(apVictim, apAttacker, aHostile, aValue);
    if (route == Accusation::Ignore)
        return;
    const ScopedSet<Actor*> scope(s_doer, apAttacker == player && s_doer ? s_doer : apAttacker);
    const LockOrder::ChangedCall mark;
    apReal(apVictim, player, aHostile, aValue);
}

void Justice::Murder(Actor* apVictim, Actor* apAttacker, Engine::SignatureOf<37426>* apReal) const
{
    auto* player = PlayerCharacter::Get();
    const auto route = Accuse(apVictim, apAttacker, player);
    if (route == Accusation::Native)
        return apReal(apVictim, apAttacker);
    if (route == Accusation::Ignore)
        return;
    const ScopedSet<Actor*> scope(s_doer, apAttacker == player && s_doer ? s_doer : apAttacker);
    const LockOrder::ChangedCall mark;
    apReal(apVictim, player);
}

void Justice::Werewolf(Actor* apWitness, Actor* apActor, Engine::SignatureOf<37428>* apReal) const
{
    const auto world = m_world.load();
    if (!world)
        return apReal(apWitness, apActor);
    if (!world->host || !m_canAct())
        return;
    auto* player = PlayerCharacter::Get();
    if (!player || (apActor != player && !Copy(apActor)))
        return apReal(apWitness, apActor);

    const ScopedSet<Actor*> scope(s_doer, apActor == player && s_doer ? s_doer : apActor);
    const LockOrder::ChangedCall mark;
    apReal(apWitness, player);
}

void Justice::Trespass(Actor* apActor, TESObjectREFR* apRef, TESForm* apOwner, uint32_t aCrime,
                       Engine::SignatureOf<37427>* apReal) const
{
    const auto world = m_world.load();
    if (!world)
        return apReal(apActor, apRef, apOwner, aCrime);
    if (!world->host || !m_canAct())
        return;
    auto* player = PlayerCharacter::Get();
    if (!player || (apActor != player && !Copy(apActor)))
        return apReal(apActor, apRef, apOwner, aCrime);

    const ScopedSet<Actor*> scope(s_doer, apActor == player && s_doer ? s_doer : apActor);
    const LockOrder::ChangedCall mark;
    apReal(player, apRef, apOwner, aCrime);
}

void* Justice::Knowledge(void* apProcess, Actor* apWitness, Actor* apTarget, Engine::SignatureOf<39515>* apReal) const
{
    if (!s_doer || apTarget != PlayerCharacter::Get())
        return apReal(apProcess, apWitness, apTarget);
    const LockOrder::ChangedCall mark;
    return apReal(apProcess, apWitness, s_doer);
}

int32_t Justice::Detection(Actor* apWitness, Actor* apTarget, uint32_t aPriority,
                           Engine::SignatureOf<37764>* apReal) const
{
    if ((s_doer || s_seen) && apTarget == PlayerCharacter::Get())
    {
        if (s_seen == apWitness && s_seen)
            return 1;
        if (apWitness == apTarget || Copy(apWitness))
            return -1000;
    }
    return apReal(apWitness, apTarget, aPriority);
}

void* Justice::Assigned(AIProcess* apProcess, void* apCrime, Engine::SignatureOf<39557>* apReal) const
{
    const auto world = m_world.load();
    if (world && world->host)
    {
        uintptr_t crime{};
        uint32_t handle{};
        bool npc{};
        int32_t level{};
        ActorLife doer{};
        auto* player = PlayerCharacter::Get();
        if (s_doer && apCrime && player && m_canAct() &&
            static_cast<CrimeEngine::Crime*>(apCrime)->Criminal == player->GetHandle().handle.iBits)
        {
            crime = reinterpret_cast<uintptr_t>(apCrime);
            if (const auto actors = m_combat.Actors())
                for (const auto& [id, row] : actors->actors)
                {
                    if (row.process != apProcess)
                        continue;
                    const auto ref = actors->Resolve(row.life);
                    auto* witness = ref.Get();
                    if (!witness || witness->currentProcess != apProcess)
                        break;
                    handle = row.handle;
                    npc = !row.Player();
                    ENGINE_FUNCTION(detection, 37764);
                    if (npc)
                    {
                        if (const auto* source = actors->Find(s_doer))
                            doer = source->life;
                        level = detection(witness, s_doer, 3);
                    }
                    break;
                }
        }
        world->input->Assign(reinterpret_cast<uintptr_t>(apProcess), crime, handle, npc, level, doer);
    }
    return apReal(apProcess, apCrime);
}

void* Justice::Judge(AIProcess* apProcess, Actor* apWitness, Engine::SignatureOf<39631>* apReal) const
{
    const auto* high = apProcess ? apProcess->highProcess : nullptr;
    if (!high || !high->pendingCrime || !apWitness)
        return apReal(apProcess, apWitness);
    const auto world = m_world.load();
    if (!world || !world->host)
        return apReal(apProcess, apWitness);
    const auto* pending = high->pendingCrime;
    const auto process = reinterpret_cast<uintptr_t>(apProcess);
    const auto crime = reinterpret_cast<uintptr_t>(pending);
    const auto handle = apWitness->GetHandle().handle.iBits;
    const auto finding = world->input->Pending(process, crime, handle);
    if (finding.decision == WitnessDecision::Native)
        return apReal(apProcess, apWitness);
    if (!m_canAct())
        return nullptr;
    if (finding.decision == WitnessDecision::Drop)
    {
        if (finding.awaiting != ActorLife{})
        {
            const auto actors = m_combat.Actors();
            const auto doer = actors ? actors->Resolve(finding.awaiting) : Reference{};
            ENGINE_FUNCTION(state, 37757);
            if (doer.Get() && !state(apWitness, doer.Get()))
                return nullptr;
        }
        if (apProcess->highProcess != high || high->pendingCrime != pending)
            return nullptr;
        ENGINE_FUNCTION(remove, 42507);
        remove(reinterpret_cast<CrimeEngine::Crime*>(high->pendingCrime), &handle);
        ENGINE_FUNCTION(clear, 39557);
        return clear(apProcess, nullptr);
    }
    const ScopedSet seen(s_seen, apWitness);
    auto* result = apReal(apProcess, apWitness);
    if (!apProcess->highProcess || apProcess->highProcess->pendingCrime != pending)
        world->input->Resolved(process, crime);
    return result;
}

void Justice::Warning(AIProcess* apProcess, Actor* apActor, Engine::SignatureOf<39673>* apReal) const
{
    const auto world = m_world.load();
    if (!world || !world->host)
        return apReal(apProcess, apActor);
    if (!m_canAct())
        return;
    ENGINE_FUNCTION(running, 39155);
    const auto* package = apProcess ? running(apProcess) : nullptr;
    if (!package || package->packType != TESPackage::kStealWarning || !package->packTarget ||
        package->packTarget->targetType != 0)
        return apReal(apProcess, apActor);
    const Reference target(package->packTarget->handle);
    auto* thief = target.Get();
    const ScopedSet<Actor*> warned(s_warned, Copy(thief) ? thief : nullptr);
    // A departed target must never make 16120 take the local player's items instead.
    const ScopedSet missing(s_missingThief, !s_warned && (!thief || thief != PlayerCharacter::Get()));
    // It runs when over 500 units from this game's player (39673). Here that is the thief.
    auto& distance = apProcess->highProcess->playerDistanceSquared;
    const auto apart = (s_warned ? s_warned : PlayerCharacter::Get())->position - apActor->position;
    const ScopedSet closer(distance, s_warned ? glm::dot(apart, apart) : distance);
    apReal(apProcess, apActor);
}

TESObjectREFR* Justice::Warned(TESObjectREFR* apPassed, bool aStart)
{
    if (Recipient(apPassed, aStart) == WarningTarget::Thief)
        return aStart ? s_doer : s_warned;
    return apPassed;
}
const NiPoint3* Justice::Turn(const NiPoint3* apPoint)
{
    return s_warned ? &s_warned->position : apPoint;
}

bool Justice::Attack(Actor* apActor, Actor* apOther, int32_t aAggression, uint8_t aFlags,
                     Engine::SignatureOf<37534>* apReal) const
{
    if (Grudge(apActor, apOther) && PlayerCharacter::Get())
    {
        const ScopedSet scope(s_doer, apOther);
        const LockOrder::ChangedCall mark;
        return apReal(apActor, PlayerCharacter::Get(), aAggression, aFlags);
    }
    return m_combat.Attack(apActor, apOther, aAggression, aFlags, apReal);
}

int32_t Justice::Reaction(Actor* apActor, Actor* apOther, bool aIgnore, Engine::SignatureOf<37667>* apReal) const
{
    const auto normal = apReal(apActor, apOther, aIgnore);
    if (normal == 1 || aIgnore || !Grudge(apActor, apOther))
        return normal;
    auto* player = PlayerCharacter::Get();
    if (!player || !player->currentProcess)
        return normal;
    const LockOrder::ChangedCall mark;
    return apReal(apActor, player, aIgnore);
}

WarningTarget Justice::Recipient(TESObjectREFR* apPassed, bool aStart)
{
    const auto* thief = aStart ? s_doer : s_warned;
    return CrimeCallbacks::Warning(apPassed == PlayerCharacter::Get(), thief != nullptr, !aStart && s_missingThief);
}

Actor* Justice::WarnedThief()
{
    return s_warned;
}
} // namespace Coop::Native
