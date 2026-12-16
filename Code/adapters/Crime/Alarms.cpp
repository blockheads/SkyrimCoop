#include <AI/AIProcess.h>
#include <Crime.h>
#include <Forms/TESFaction.h>
#include <Forms/TESPackage.h>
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

TESObjectREFR*& LockTarget()
{
    static const VersionDbPtr<TESObjectREFR*> target(406271);
    return *target.Get();
}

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

Suspect Justice::Identify(const Actor* apActor) const
{
    if (!apActor)
        return Suspect::Missing;
    if (apActor == PlayerCharacter::Get())
        return Suspect::Here;
    return Copy(apActor) ? Suspect::OtherPlayer : Suspect::Npc;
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
        if (!CrimeCallbacks::CanAlarm(
                {true, true, target->GetHandle().handle.iBits == aDeed.container->handle, same}))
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

    auto* owner = target->GetOwner();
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
    const auto present = CrimeCallbacks::Keeper(
        {keeper ? keeper->formID : 0, keeper && keeper->currentProcess, Identify(keeper)});
    const auto alarm =
        CrimeCallbacks::TheftAlarm({target->formID, ItemId{owner->formID}}, created, same, present);
    if (alarm)
        steal(player, alarm->form == target->formID ? target : keeper, target->baseForm, aDeed.stack.count, 0, owner,
              true);
}

void Justice::StealAlarm(Actor* apActor, TESObjectREFR* apRef, TESForm* apItem, int32_t aCount, int32_t aTotal,
                         TESForm* apOwner, bool aWarn, Engine::SignatureOf<37422>* apReal) const
{
    const auto world = m_world.load();
    const auto route = world ? CrimeCallbacks::TheftRoute({world->host, m_canAct(), Identify(apActor),
                                                           !apItem && aTotal > 0, s_doer != nullptr})
                             : Accusation::Native;
    if (route == Accusation::Native)
        return apReal(apActor, apRef, apItem, aCount, aTotal, apOwner, aWarn);
    if (route != Accusation::Party)
        return;
    const ScopedSet scope(s_doer, s_doer ? s_doer : apActor);
    apReal(apActor, apRef, apItem, aCount, aTotal, apOwner, aWarn);
    // A warning advances the player's counter without writing any faction's gold.
    world->input->Changed();
}

void Justice::CaughtPicking(PlayerCharacter* apPlayer, TESObjectREFR* apVictim, TESForm* apItem, int32_t aCount,
                            Engine::SignatureOf<37423>* apReal) const
{
    const auto world = m_world.load();
    if (!world || apPlayer != PlayerCharacter::Get())
        return apReal(apPlayer, apVictim, apItem, aCount);
    auto* target = Cast<Actor>(apVictim);
    const auto route = CrimeCallbacks::CaughtRoute(world->host, m_canAct(), Identify(target));
    if (route == Accusation::Report)
        world->input->Alarm({.player = Body(apPlayer, true), .victim = Body(target, false)});
    if (route != Accusation::Party)
        return;
    const ScopedSet<Actor*> scope(s_doer, s_doer ? s_doer : apPlayer);
    apReal(apPlayer, apVictim, apItem, aCount);
}

void Justice::Pickpocket(ActorLife aPlayer, ActorLife aVictim)
{
    const auto actors = m_combat.Actors();
    auto* player = PlayerCharacter::Get();
    if (!actors || !player)
        return;
    const auto thief = actors->Resolve(aPlayer);
    const auto victim = actors->Resolve(aVictim);
    const auto* cell = thief.Get() ? thief.Get()->GetParentCellEx() : nullptr;
    if (!CrimeCallbacks::CanAlarm({m_canAct(), thief.Get() != nullptr, victim.Get() != nullptr,
                                   cell && victim.Get() && cell == victim.Get()->GetParentCellEx()}))
        return;
    const ScopedSet scope(s_doer, thief.Get());
    ENGINE_FUNCTION(alarm, 37423);
    alarm(player, victim.Get(), nullptr, 0);
}

uintptr_t Justice::OpenLock(TESObjectREFR* apRef, Engine::SignatureOf<51959>* apReal) const
{
    if (const auto world = m_world.load(); world && CrimeCallbacks::CountsOpening(world->host, m_canAct()))
        ++world->opening;
    return apReal(apRef);
}

bool Justice::LockCrime(void* apMenu, Engine::SignatureOf<51981>* apReal) const
{
    const auto world = m_world.load();
    if (!world)
        return apReal(apMenu);
    auto* player = PlayerCharacter::Get();
    if (!player)
        return false;
    const auto* target = LockTarget();
    const LockAttempt attempt{world->host, m_canAct(), world->opening.load(), world->caught.load(),
                              target ? target->formID : 0};
    switch (CrimeCallbacks::Lock(attempt))
    {
    case LockStep::Ignore:
        return false;
    case LockStep::Caught:
        static_cast<CrimeEngine::LockpickMenu*>(apMenu)->Reported = true;
        return true;
    case LockStep::Report:
        world->input->Alarm({.player = Body(player, true), .lock = attempt.lock, .opening = attempt.opening});
        return false;
    case LockStep::Party:
        break;
    }
    const ScopedSet<Actor*> scope(s_doer, s_doer ? s_doer : player);
    return apReal(apMenu);
}

bool Justice::TryLock(ActorLife aPlayer, uint32_t aLock)
{
    const auto actors = m_combat.Actors();
    auto* player = PlayerCharacter::Get();
    if (!actors || !player || !ProcessLists::Get())
        return false;
    const auto thief = actors->Resolve(aPlayer);
    auto* target = Cast<TESObjectREFR>(TESForm::GetById(aLock));
    const bool lock = target && !target->IsDeleted() && target->formType == FormType::Reference;
    const auto* cell = lock ? target->GetParentCellEx() : nullptr;
    if (!CrimeCallbacks::CanAlarm({m_canAct(), thief.Get() != nullptr, lock,
                                   cell && thief.Get() && cell == thief.Get()->GetParentCellEx()}))
        return false;
    const ScopedSet scope(s_doer, thief.Get());
    const ScopedSet active(LockTarget(), target);
    CrimeEngine::LockpickMenu menu;
    ENGINE_FUNCTION(check, 51981);
    return check(&menu);
}

void Justice::Caught(uint32_t aOpening)
{
    if (const auto world = m_world.load(); world && CrimeCallbacks::AcceptsCaught(world->opening, aOpening))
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
    apReal(apVictim, player);
}

void Justice::Werewolf(Actor* apWitness, Actor* apActor, Engine::SignatureOf<37428>* apReal) const
{
    const auto world = m_world.load();
    if (!world)
        return apReal(apWitness, apActor);
    const auto route = CrimeCallbacks::SightingRoute(world->host, m_canAct(), Identify(apActor));
    if (route == Accusation::Native)
        return apReal(apWitness, apActor);
    if (route != Accusation::Party)
        return;
    auto* player = PlayerCharacter::Get();
    const ScopedSet<Actor*> scope(s_doer, apActor == player && s_doer ? s_doer : apActor);
    apReal(apWitness, player);
}

void Justice::Trespass(Actor* apActor, TESObjectREFR* apRef, TESForm* apOwner, uint32_t aCrime,
                       Engine::SignatureOf<37427>* apReal) const
{
    const auto world = m_world.load();
    if (!world)
        return apReal(apActor, apRef, apOwner, aCrime);
    const auto route = CrimeCallbacks::SightingRoute(world->host, m_canAct(), Identify(apActor));
    if (route == Accusation::Native)
        return apReal(apActor, apRef, apOwner, aCrime);
    if (route != Accusation::Party)
        return;
    auto* player = PlayerCharacter::Get();
    const ScopedSet<Actor*> scope(s_doer, apActor == player && s_doer ? s_doer : apActor);
    apReal(player, apRef, apOwner, aCrime);
}

void* Justice::Knowledge(void* apProcess, Actor* apWitness, Actor* apTarget, Engine::SignatureOf<39515>* apReal) const
{
    const bool doer = CrimeCallbacks::AsksForDoer(s_doer != nullptr, apTarget == PlayerCharacter::Get());
    return apReal(apProcess, apWitness, doer ? s_doer : apTarget);
}

int32_t Justice::Detection(Actor* apWitness, Actor* apTarget, uint32_t aPriority,
                           Engine::SignatureOf<37764>* apReal) const
{
    if (s_doer || s_seen) // The common detection call has neither scope.
    {
        const auto known = CrimeCallbacks::Detection({s_doer != nullptr, s_seen != nullptr,
                                                      apTarget == PlayerCharacter::Get(), s_seen && s_seen == apWitness,
                                                      apWitness == apTarget || Copy(apWitness)});
        if (known)
            return *known;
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
    const bool playing = m_canAct();
    bool present{}, detected{};
    if (playing && finding.awaiting != ActorLife{})
    {
        const auto actors = m_combat.Actors();
        const auto doer = actors ? actors->Resolve(finding.awaiting) : Reference{};
        ENGINE_FUNCTION(state, 37757);
        present = doer.Get() != nullptr;
        detected = present && state(apWitness, doer.Get());
    }
    switch (CrimeCallbacks::Witness(finding, playing, present, detected))
    {
    case WitnessStep::Native:
        return apReal(apProcess, apWitness);
    case WitnessStep::Wait:
        return nullptr;
    case WitnessStep::Drop:
    {
        if (apProcess->highProcess != high || high->pendingCrime != pending)
            return nullptr;
        ENGINE_FUNCTION(remove, 42507);
        remove(reinterpret_cast<CrimeEngine::Crime*>(high->pendingCrime), &handle);
        ENGINE_FUNCTION(clear, 39557);
        return clear(apProcess, nullptr);
    }
    case WitnessStep::Seen:
        break;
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
    const auto suspected = CrimeCallbacks::Suspected(Identify(thief));
    const ScopedSet<Actor*> warned(s_warned, suspected == WarningTarget::Thief ? thief : nullptr);
    const ScopedSet missing(s_missingThief, suspected == WarningTarget::Departed);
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
        return apReal(apActor, PlayerCharacter::Get(), aAggression, aFlags);
    }
    return m_combat.Attack(apActor, apOther, aAggression, aFlags, apReal);
}

int32_t Justice::Reaction(Actor* apActor, Actor* apOther, bool aIgnore, Engine::SignatureOf<37667>* apReal) const
{
    const auto normal = apReal(apActor, apOther, aIgnore);
    if (!CrimeCallbacks::ReactsToParty(normal, aIgnore) || !Grudge(apActor, apOther))
        return normal;
    auto* player = PlayerCharacter::Get();
    return player && player->currentProcess ? apReal(apActor, player, aIgnore) : normal;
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
