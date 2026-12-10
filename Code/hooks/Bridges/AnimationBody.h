#pragma once

#include <animation/IAnimationBody.h>

struct Actor;
struct World;

// Skyrim's actors as animation playback needs them (sync/copy/Animation), and the graph job's half.
struct AnimationBody final : IAnimationBody
{
    [[nodiscard]] bool Exists(uint32_t aFormId) const noexcept override;
    [[nodiscard]] bool IsDead(uint32_t aFormId) const noexcept override;
    [[nodiscard]] bool IsCopy(uint32_t aFormId) const noexcept override;
    [[nodiscard]] bool IsMount(uint32_t aFormId) const noexcept override;
    [[nodiscard]] bool InKillMove(uint32_t aFormId) const noexcept override;
    [[nodiscard]] bool InPairClip(uint32_t aFormId) const noexcept override;
    [[nodiscard]] bool GraphReady(uint32_t aFormId) const noexcept override;
    [[nodiscard]] uint8_t KnockState(uint32_t aFormId) const noexcept override;
    [[nodiscard]] State StateOf(uint32_t aFormId) const noexcept override;
    [[nodiscard]] float Direction(uint32_t aFormId) const noexcept override;
    [[nodiscard]] Action KindOf(uint32_t aActionId) const noexcept override;
    void DriveGraph(const CopyActor& acCopy) noexcept override;
    void SetState(const CopyActor& acCopy, State aState) noexcept override;
    void SetLatestAnimation(const CopyActor& acCopy, const ActionEvent& acAction) noexcept override;
    bool LoadGraphStateFlags(const CopyActor& acCopy, const std::string& acState) noexcept override;
    bool LoadGraphState(const CopyActor& acCopy, const std::string& acState) noexcept override;
    bool StartPair(const CopyActor& acCopy, const OwnedActor& acOwn, const ActionEvent& acAction) noexcept override;
    void KillBesideGraph(const CopyActor& acCopy, const ActionEvent& acAction) noexcept override;
    void StandUp(const CopyActor& acCopy) noexcept override;
};
