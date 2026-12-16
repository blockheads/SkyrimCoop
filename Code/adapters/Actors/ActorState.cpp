#include <Actor.h>
#include <adapters/Actors/ActorCopies.h>
#include <atomic>

namespace Coop::Native
{
void ActorCopies::Entry::RestoreState(Actor& aActor, const ActorCondition& aState)
{
    // A pool write can start a death before the rest of this frame's correction.
    if (aActor.IsDeleted() || aActor.IsDead())
        return;
    // 37951 and the blocking actions in 39004 set these bits without a persistent graph event.
    // RestorePosture never copies a death or reanimation over a local transition.
    auto& state = aActor.actorState;
    const std::atomic_ref<uint32_t> flags(state.flags1);
    uint32_t before = flags.load(std::memory_order_relaxed);
    uint32_t after{};
    do
    {
        const auto posture = RestorePosture(ActorState::LifeStateOf(before), aState);
        if (!posture)
            return;
        after = (before & ~(1u << 9)) | (uint32_t{posture->sneaking} << 9);
        if (posture->life)
            after = (after & ~(0xfu << 21)) | (uint32_t{*posture->life} << 21);
    } while (before != after && !flags.compare_exchange_weak(before, after, std::memory_order_relaxed));
    const std::atomic_ref<uint32_t> actions(state.flags2);
    if (aState.blocking)
        actions.fetch_or(0x100u, std::memory_order_relaxed);
    else
        actions.fetch_and(~0x100u, std::memory_order_relaxed);
}
} // namespace Coop::Native
