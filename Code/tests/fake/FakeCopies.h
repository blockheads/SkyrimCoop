#pragma once
#include <copy/CopyPort.h>
#include <functional>
#include <map>
#include <utility>

namespace Coop::Tests
{
struct FakeCopies final : CopyPort
{
    std::optional<ActorReport> player;
    std::vector<RegistrationChange> changes;
    std::map<SubjectId, NativeActor> actors;
    [[nodiscard]] std::optional<ActorReport> ReadPlayer() const override
    {
        return player;
    }
    std::vector<RegistrationChange> Changes() override
    {
        for (const auto& [id, actor] : actors)
        {
            auto& previous = m_hands[id];
            if (previous != actor.hands)
            {
                changes.push_back({actor.key, actor.key});
                previous = actor.hands;
            }
        }
        return std::exchange(changes, {});
    }
    bool Clear(bool) override
    {
        m_hands.clear();
        actors.clear();
        return true;
    }
    uint64_t registration{};
    uint32_t nextForm{0xFF000012};
    bool hasProcess{true};
    std::vector<BuildStep> calls;
    std::function<void()> reenter;
    std::optional<BuildStep> refuse;

    [[nodiscard]] std::optional<NativeActor> Observe(WorldId aWorld, SubjectId aId) const override;
    void Create(WorldId aWorld, ActorLife aBody, const Appearance& aLooks) override;
    void Retire(const PlaybackActor& aActor) override;
    void SetAppearance(const PlaybackActor& aActor, const Appearance& aLooks) override;
    void Paint(const PlaybackActor& aActor, const std::vector<Tints::Entry>& aTints) override;
    void Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems) override;
    void Equip(const PlaybackActor& aActor, const Hands& aHands) override;
    void Restore(const PlaybackActor& aActor, const ActorCondition& aState) override;
    void Rebuild(SubjectId aId);

  private:
    std::map<SubjectId, Hands> m_hands;
    NativeActor* Resolve(const PlaybackActor& aActor, BuildStep aCall);
};
} // namespace Coop::Tests
