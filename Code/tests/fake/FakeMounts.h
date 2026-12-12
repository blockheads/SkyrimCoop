#pragma once
#include <fake/FakePlayback.h>
#include <mounts/MountPort.h>
#include <set>

namespace Coop::Tests
{
struct FakeMounts final : MountPort
{
    explicit FakeMounts(FakePlayback& aPlayback) : playback(aPlayback)
    {
    }
    FakePlayback& playback;
    std::map<SubjectId, Interaction> links, slots;
    std::map<SubjectId, Saddle> controllers, graphs;
    std::set<SubjectId> hidden, steering, standing, exiting, suppressed;
    std::vector<Interaction> pairs, stops, repairs;
    std::vector<Saddle> unbound, released, seated;
    uint64_t serial{}, tick{900};
    int starts{}, quick{}, attaches{}, drains{};
    bool startReturn{true}, attachStart{true}, gettingOnOff{}, riderPairClip{}, pending{}, quickReturn{true};
    bool controller{true}, graph{true};
    std::optional<Saddle> reading;
    std::function<void()> nested;
    std::function<void()> onSeat;

    [[nodiscard]] SeatView Observe(WorldId aWorld, ActorLife aRider, ActorLife aHorse) const override;
    [[nodiscard]] bool Start(const RidePress& aPress) override;
    void EndPair(const Interaction& aLink) override;
    void StopRiding(const Interaction& aLink) override;
    void SetSteering(const Interaction& aLink, bool aEnabled) override;
    void PutOnMount(const MountNodes& aNodes, const Boarding& aOffer) override;
    void Link(const MountNodes& aNodes, ActionId aAction) override;
    void SeatOnMount(const Saddle& aSeat) override;
    void RestoreSlot(const Interaction& aDriver) override;
    void UnbindGraph(const Saddle& aSeat) override;
    void ReleaseController(const Saddle& aSeat) override;
    [[nodiscard]] uint32_t Readers(const Saddle& aSeat) const override;
    void DrainReaders() override;
    [[nodiscard]] Interaction Remove(SubjectId aRider);

  private:
    [[nodiscard]] std::optional<ActorKey> Key(ActorLife aBody) const;
    [[nodiscard]] bool Live(const MountNodes& aNodes) const;
    void Attach(const MountNodes& aNodes, ActionId aAction, uint64_t aPress);
};
} // namespace Coop::Tests
