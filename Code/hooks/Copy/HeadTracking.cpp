// A copy's head turns where its owner's does: its owner's headtrack slots, put in before its own tracking runs.
#include <AI/AIProcess.h>
#include <Actor.h>
#include <ActorExtension.h>
#include <AiStateEvents.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <ScopedSet.h>
#include <crime/DetectionRules.h>

#include <algorithm>
#include <array>

namespace
{
// A copy's ProcessTracking is running on this thread.
thread_local bool s_copyTracking = false;

// Actor__GetFreshDetectionStateOf (37758): the actor's fresh detection state of a target, null with none.
// ProcessTracking asks it of this game's player and drops the look when it is not detected; a copy's does not ask.
struct DetectionStateOf : Hooks::Detour<37758>
{
    static CrimeEngine::DetectionState* Hook(Actor* apActor, Actor* apTarget, uint32_t aPriority)
    {
        if (!DetectionRules::HeadTrackAsksDetection(s_copyTracking))
            return nullptr;
        return Real(apActor, apTarget, aPriority);
    }
};

// Actor::ProcessTracking (38009, vfunc 0x122, from Actor::UpdateAnimation): a copy runs no AI, so its owner's slots
// (AiStateEvents) are put in first.
struct ProcessTracking : Hooks::OnCopy<38009>
{
    static void Hook(CopyRef aCopy, float aDelta, NiAVObject* apObject)
    {
        HighProcessData* pHigh = aCopy->currentProcess ? aCopy->currentProcess->highProcess : nullptr;
        if (!pHigh || !AiStateEvents::Started())
            return Real(aCopy.Get(), aDelta, apObject);
        const auto& cSeen = ExtensionOf(*aCopy.Get())->HeadTrack;
        std::array<uint32_t, HighProcessData::kHeadTrackTypes> targets{};
        std::ranges::transform(cSeen, targets.begin(),
                               [](const auto& acSlot) { return acSlot.load(std::memory_order_relaxed); });
        pHigh->SetHeadTrackTargets(targets);
        const ScopedSet cScope(s_copyTracking, true);
        Real(aCopy.Get(), aDelta, apObject);
    }
};

Hooks::Initializer s_copyHeadTrackingHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<DetectionStateOf>();
    Hooks::Install<ProcessTracking>();
});
} // namespace
