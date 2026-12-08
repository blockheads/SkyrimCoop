#pragma once

#include <Structs/ActionEvent.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>

struct AnimationReplayStep
{
    enum : uint8_t { kIdle, kClips, kAction, kBusy, kTaken, kRefused };
    std::atomic<uint8_t> Phase{kIdle};
    uint8_t Retries = 0;
    ActionEvent Action{};
    bool PairHere = false; // a paired action whose instance is made here (ReplayState::PairsHere), decided on the game thread
    // Set when the action's clips are in, as an owner's game waits for them (RunActionAnimationLoadedCallback).
    std::shared_ptr<std::atomic<bool>> ClipsLoaded;
};

// Whether a step in kClips may go on: its clips are in, or they are not coming. A clip started without its file
// lasts 0.01333 s (hkbClipGenerator 59263) and the graph skips it.
[[nodiscard]] inline bool ClipWaitOver(const AnimationReplayStep& acStep, uint32_t aUpdatesWaited) noexcept
{
    constexpr uint32_t cMaxClipWaitUpdates = 120;
    return !acStep.ClipsLoaded || acStep.ClipsLoaded->load(std::memory_order_acquire) || aUpdatesWaited > cMaxClipWaitUpdates;
}

// Called once per graph update (20123): plays the staged action.
template <class Play> void RunAnimationReplayStep(AnimationReplayStep& aStep, Play&& aPlay)
{
    using Step = AnimationReplayStep;
    uint8_t phase = aStep.Phase.load(std::memory_order_acquire);
    if (phase != Step::kAction)
        return;
    if (!aStep.Phase.compare_exchange_strong(phase, Step::kBusy, std::memory_order_acq_rel))
        return;
    constexpr uint8_t cMaxRetries = 3;
    if (std::forward<Play>(aPlay)())
        aStep.Phase.store(Step::kTaken, std::memory_order_release);
    else
        aStep.Phase.store(aStep.Retries++ < cMaxRetries ? Step::kAction : Step::kRefused, std::memory_order_release);
}
