#pragma once
#include <fake/FakePlayback.h>
#include <game/Game.h>
#include <mounts/MountPort.h>
#include <movement/OverlapTypes.h>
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
    std::set<SubjectId> pairedHorses;
    std::vector<Interaction> pairs, horsePairs, exits, stops, repairs;
    std::vector<ActorLife> defaultPoses;
    std::vector<HorseReport> horses;
    std::vector<ActorSource> population;
    std::vector<Saddle> unbound, released, seated;
    uint64_t serial{}, tick{900};
    int starts{}, quick{}, attaches{}, drains{};
    bool startReturn{true}, attachStart{true}, gettingOnOff{}, riderPairClip{}, pending{}, quickReturn{true};
    bool controller{true}, graph{true}, horseChanging{}, horseCollides{true}, swimming{};
    std::optional<Saddle> reading;
    std::function<void()> nested;
    std::function<void()> onSeat;

    void Publish(WorldId, std::span<const ActorSource> aSources, uint64_t) override
    {
        population.assign(aSources.begin(), aSources.end());
    }
    [[nodiscard]] std::optional<ActorSource> Source(WorldId aWorld, ActorLife aHorse) const override
    {
        if (const auto key = Key(aHorse); key && key->world == aWorld)
            return ActorSource{aHorse, key->form, key->form};
        return {};
    }
    [[nodiscard]] HorseSurvey Horses() const override;
    [[nodiscard]] std::optional<Interaction> Adopt(const MountNodes& aNodes, const RidePress& aPress) override;
    [[nodiscard]] SeatView Observe(WorldId aWorld, ActorLife aRider, ActorLife aHorse) const override;
    [[nodiscard]] bool Activate(Game& aGame, ActorLife aRider, ActorLife aHorse);
    [[nodiscard]] bool Start(const RidePress& aPress);
    void FinishApproach(const RidePress& aPress);
    void EndPair(const Interaction& aLink) override;
    void EndHorsePair(const Interaction& aDriver) override;
    void LeaveSaddle(const Interaction& aLink) override;
    [[nodiscard]] std::vector<CopyExit> TakeCopyExits() override;
    [[nodiscard]] ExitReading ReadCopyExit(const ActorKey& aCopy) const override;
    void FinishCopyExit(const ActorKey& aCopy) override;
    [[nodiscard]] SeatView ObserveLanding(const ActorKey& aRider) const override;
    void ResetPassengerPose(const ActorKey& aRider) override;
    void StopRiding(const Interaction& aLink) override;
    void LandRider(const Interaction& aLink) override;
    [[nodiscard]] bool PushesHorse(ActorLife aRider, ActorLife aHorse, Location aPlace);
    [[nodiscard]] bool RestsOnSeatedRider(ActorLife aRider, ActorLife aHorse, Location aPlace);
    void SetSteering(const Interaction& aLink, bool aEnabled) override;
    void PutOnMount(const MountNodes& aNodes, const Boarding& aOffer) override;
    void Link(const MountNodes& aNodes, ActionId aAction) override;
    void SeatOnMount(const Saddle& aSeat) override;
    void RestoreSlot(const Interaction& aDriver) override;
    void UnbindGraph(const Saddle& aSeat) override;
    void ReleaseController(const Saddle& aSeat) override;
    [[nodiscard]] uint32_t Readers(const Saddle& aSeat) const override;
    void DrainReaders() override;
    [[nodiscard]] std::vector<Interaction> Links(WorldId aWorld) const override;
    void Retire(WorldId aWorld) override;
    [[nodiscard]] Interaction Remove(SubjectId aRider);
    void Unhorse(SubjectId aMoved); // whoever rides the moved horse, or the moved rider
    std::vector<Interaction> unhorsed;

  private:
    [[nodiscard]] bool Meets(ActorLife aRider, ActorLife aHorse, Location aPlace, uint32_t aLayer);
    PlayerOverlaps m_overlaps;
    std::map<uint64_t, PlayerOverlaps> m_filtered;
    std::optional<Saddle> m_soloSeat;
    [[nodiscard]] std::optional<ActorKey> Key(ActorLife aBody) const;
    [[nodiscard]] bool Live(const MountNodes& aNodes) const;
    void Attach(const MountNodes& aNodes, ActionId aAction, uint64_t aPress);
};
} // namespace Coop::Tests
