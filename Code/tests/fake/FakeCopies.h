#pragma once
#include <copy/CopyPort.h>
#include <functional>
#include <map>

namespace Coop::Tests
{
struct FakeCopies final : CopyPort
{
    std::map<SubjectId, NativeActor> actors;
    uint64_t registration{};
    uint32_t nextForm{0xFF000012};
    bool hasProcess{true};
    std::vector<BuildStep> calls;
    std::function<void()> reenter;
    std::optional<BuildStep> refuse;

    [[nodiscard]] std::optional<NativeActor> Observe(WorldId aWorld, SubjectId aId) const override;
    void Create(WorldId aWorld, ActorLife aBody, uint32_t aBase) override;
    void Retire(const PlaybackActor& aActor) override;
    void SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks) override;
    void Paint(const PlaybackActor& aActor, const std::vector<uint32_t>& aTints) override;
    void Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems) override;
    void Equip(const PlaybackActor& aActor, const Hands& aHands) override;
    void Restore(const PlaybackActor& aActor, const ActorCondition& aState) override;
    void Rebuild(SubjectId aId);

  private:
    NativeActor* Resolve(const PlaybackActor& aActor, BuildStep aCall);
};
} // namespace Coop::Tests
