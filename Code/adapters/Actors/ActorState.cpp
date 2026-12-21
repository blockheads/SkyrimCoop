#include <Actor.h>
#include <adapters/Actors/ActorCopies.h>
#include <atomic>

namespace Coop::Native
{
void ActorCopies::Entry::HoldBleedout(Actor& aActor, bool aCopy, bool aDead, uint8_t aDown)
{
    const std::atomic_ref<uint32_t> flags(aActor.flags2);
    const bool had = (flags.load(std::memory_order_relaxed) & Actor::kNoBleedoutRecovery) != 0;
    const auto next = DecideBleedoutHold(aCopy, aDead, aDown, had, heldBleedout);
    if (next.action == BleedoutAction::Set)
        flags.fetch_or(Actor::kNoBleedoutRecovery, std::memory_order_relaxed);
    else if (next.action == BleedoutAction::Clear)
        flags.fetch_and(~Actor::kNoBleedoutRecovery, std::memory_order_relaxed);
    heldBleedout = next.holding;
}

void ActorCopies::Entry::RestoreState(Actor& aActor, const ActorCondition& aState)
{
    if (aActor.IsDeleted())
        return;
    // A pool write can start a death before the rest of this frame's correction.
    if (aActor.IsDead())
    {
        HoldBleedout(aActor, true, true, 0);
        return;
    }
    // 37951 and the blocking actions in 39004 set these bits without a persistent graph event.
    // Never copy death, reanimation, knockdown, furniture or attack state over a local transition.
    auto& state = aActor.actorState;
    const std::atomic_ref<uint32_t> flags(state.flags1);
    uint32_t before = flags.load(std::memory_order_relaxed);
    const auto initial = ActorState::LifeStateOf(before);
    // Hold kNoBleedoutRecovery before life state 8 is visible so 38632/38633 cannot clear it.
    if (!aState.dead && aState.down == ActorState::kLifeBleedout &&
        (initial == ActorState::kLifeAlive || initial == ActorState::kLifeEssentialDown ||
         initial == ActorState::kLifeBleedout))
        HoldBleedout(aActor, true, false, ActorState::kLifeBleedout);
    uint32_t after{};
    do
    {
        after = (before & ~(1u << 9)) | (uint32_t{aState.sneaking} << 9);
        const auto life = ActorState::LifeStateOf(before);
        if (life == ActorState::kLifeDying || life == ActorState::kLifeDead)
        {
            HoldBleedout(aActor, true, true, 0);
            return;
        }
        if (!aState.dead &&
            (aState.down == ActorState::kLifeAlive || aState.down == ActorState::kLifeEssentialDown ||
             aState.down == ActorState::kLifeBleedout) &&
            (life == ActorState::kLifeAlive || life == ActorState::kLifeEssentialDown ||
             life == ActorState::kLifeBleedout))
            after = (after & ~(0xfu << 21)) | (uint32_t{aState.down} << 21);
    } while (before != after && !flags.compare_exchange_weak(before, after, std::memory_order_relaxed));
    HoldBleedout(aActor, true, aState.dead, ActorState::LifeStateOf(after));
    const std::atomic_ref<uint32_t> actions(state.flags2);
    if (aState.blocking)
        actions.fetch_or(0x100u, std::memory_order_relaxed);
    else
        actions.fetch_and(~0x100u, std::memory_order_relaxed);
}
} // namespace Coop::Native
