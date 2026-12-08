#pragma once

#include "FakeEngine.h"

#include <animation/IAnimationBody.h>

// The fake engine's actors as animation playback needs them (IAnimationBody).
struct FakeAnimationBody final : IAnimationBody
{
    explicit FakeAnimationBody(FakeEngine& aEngine) noexcept : Engine(aEngine) {}

    [[nodiscard]] bool Exists(uint32_t aFormId) const noexcept override { return Engine.ActorExists(aFormId); }
    [[nodiscard]] bool IsDead(uint32_t aFormId) const noexcept override { return Engine.Actors.at(aFormId).Dead; }
    [[nodiscard]] bool IsCopy(uint32_t aFormId) const noexcept override { return Engine.Actors.at(aFormId).Copy; }
    [[nodiscard]] bool IsPlayer(uint32_t aFormId) const noexcept override { return Engine.Actors.at(aFormId).Player; }
    [[nodiscard]] bool IsMount(uint32_t aFormId) const noexcept override { return Engine.IsActorMount(aFormId); }
    [[nodiscard]] bool InKillMove(uint32_t aFormId) const noexcept override { return Engine.Actors.at(aFormId).InKillMove; }
    [[nodiscard]] bool InPairClip(uint32_t aFormId) const noexcept override { return Engine.Actors.at(aFormId).InPairClip; }
    // HoldDeathActions: a test's lever, the copy's replay held back.
    [[nodiscard]] bool GraphReady(uint32_t aFormId) const noexcept override { return Engine.IsAnimationGraphReady(aFormId) && !Engine.HoldDeathActions; }
    [[nodiscard]] uint8_t KnockState(uint32_t aFormId) const noexcept override { return Engine.KnockStateOf(aFormId); }
    [[nodiscard]] State StateOf(uint32_t aFormId) const noexcept override { return {Engine.Actors.at(aFormId).State1, Engine.Actors.at(aFormId).State2}; }
    [[nodiscard]] float Direction(uint32_t) const noexcept override { return 0.f; }
    [[nodiscard]] Action KindOf(uint32_t aActionId) const noexcept override
    {
        return aActionId == FakeEngine::kActionGetUp ? Action::kGetUp : aActionId == FakeEngine::kActionRagdoll ? Action::kRagdoll : Action::kOther;
    }

    AnimationReplayStep& Step(const CopyActor& acCopy) noexcept override { return Engine.Actors.at(acCopy.FormId()).Replay; }
    uint8_t& PairStops(const CopyActor& acCopy) noexcept override { return Engine.Actors.at(acCopy.FormId()).PairStops; }
    [[nodiscard]] uint32_t ClashPartner(uint32_t aFormId) const noexcept override { return Engine.Actors.at(aFormId).ClashPartner; }
    [[nodiscard]] uint64_t PoseHeldUntil(uint32_t aFormId) const noexcept override { return Engine.Actors.at(aFormId).PoseHeldUntil; }

    void DriveGraph(const CopyActor&) noexcept override {}
    void SetState(const CopyActor& acCopy, State aState) noexcept override
    {
        Engine.Actors.at(acCopy.FormId()).State1 = aState.Flags1;
        Engine.Actors.at(acCopy.FormId()).State2 = aState.Flags2;
    }
    void SetLatestAnimation(const CopyActor& acCopy, const ActionEvent& acAction) noexcept override
    {
        if (const auto it = Engine.Actors.find(acCopy.FormId()); it != Engine.Actors.end())
            it->second.LatestAnimation = acAction;
    }
    bool LoadGraphStateFlags(const CopyActor& acCopy, const std::string& acState) noexcept override
    {
        return Engine.LoadGraphStateFlags(acCopy.FormId(), acState);
    }
    bool LoadGraphState(const CopyActor& acCopy, const std::string& acState) noexcept override
    {
        return Engine.LoadActorGraphStateOf(acCopy.FormId(), acState);
    }
    std::shared_ptr<std::atomic<bool>> RequestClips(const CopyActor& acCopy, const std::string& acEvent) noexcept override
    {
        return Engine.RequestActionClips(acCopy.FormId(), acEvent);
    }
    bool PlayReplayed(const CopyActor& acCopy, const AnimationReplayStep& acStep) noexcept override
    {
        return Engine.PlayReplayed(acCopy.FormId(), acStep.Action);
    }
    void StopPairClip(uint32_t aFormId) noexcept override { Engine.StopPairClip(aFormId); }
    void EnterKillMove(uint32_t aFormId, uint32_t aKiller) noexcept override
    {
        Engine.Actors.at(aFormId).InKillMove = true;
        if (aKiller)
            Engine.Actors.at(aFormId).Killer = aKiller;
    }
    void YieldPair(const CopyActor& acCopy, const OwnedActor& acOwn) noexcept override { Engine.YieldPairOf(acOwn.FormId(), acCopy.FormId()); }
    void KillBesideGraph(const CopyActor& acCopy, const ActionEvent& acAction) noexcept override
    {
        Engine.KillBesideGraph(acCopy.FormId(), acAction);
    }
    bool KillWithDeathAction(const CopyActor& acCopy, const ActionEvent& acAction) noexcept override
    {
        Engine.ReplayDeathAction(acCopy.FormId(), acAction);
        return true;
    }
    void StandUp(const CopyActor& acCopy) noexcept override { Engine.StandUp(acCopy.FormId()); }

    FakeEngine& Engine;
};
