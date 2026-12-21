#pragma once
#include <Functions/Actor.h>
#include <Functions/Mounts.h>
#include <Functions/References.h>
#include <NoCopyMove.h>
#include <memory>
#include <mounts/MountPort.h>
#include <span>
#include <vector>

struct BSString;
namespace Coop::Native
{
class ActorAnimation;
class ActorCopies;
struct RideState;

struct RideInput
{
    std::optional<RidePress> (*begin)(WorldId, ActorLife, ActorLife);
    void (*started)(WorldId, const RidePress&, bool, std::optional<Interaction>);
    bool (*board)(WorldId, ActorLife, ActorLife, bool);
    void (*detached)(const Interaction&);
    bool (*driving)(WorldId, ActorLife);
};

class Riding final : public MountPort
{
  public:
    Riding(ActorCopies& aCopies, ActorAnimation& aAnimation);
    ~Riding() override;
    NO_COPY_MOVE(Riding);
    void Install(RideInput aInput);
    void Shutdown();
    static void DetachJobs();
    void Publish(WorldId aWorld, std::span<const ActorSource> aSources, uint64_t aNow) override;
    [[nodiscard]] std::optional<ActorSource> Source(WorldId aWorld, ActorLife aHorse) const override;
    [[nodiscard]] HorseSurvey Horses() const override;
    [[nodiscard]] std::optional<Interaction> Adopt(const MountNodes& aNodes, const RidePress& aPress) override;
    [[nodiscard]] static bool Driving(const Actor* apActor);

    [[nodiscard]] SeatView Observe(WorldId aWorld, ActorLife aRider, ActorLife aHorse) const override;
    void EndHorsePair(const Interaction& aDriver) override;
    void LeaveSaddle(const Interaction& aLink) override;
    [[nodiscard]] std::vector<CopyExit> TakeCopyExits() override;
    [[nodiscard]] ExitReading ReadCopyExit(const ActorKey& aCopy) const override;
    void FinishCopyExit(const ActorKey& aCopy) override;
    [[nodiscard]] SeatView ObserveLanding(const ActorKey& aRider) const override;
    void ResetPassengerPose(const ActorKey& aRider) override;
    void EndPair(const Interaction& aLink) override;
    void DismountSummon(uint32_t aHorseHandle);
    void StopRiding(const Interaction& aLink) override;
    void LandRider(const Interaction& aLink) override;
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

    // Static entry points for Hooks::MountCallbacks. Only Publish visits the actor registry.
    static bool Initiate(Actor* apRider, Actor* apHorse, Engine::SignatureOf<37905>* apOriginal);
    static bool Offer(TESObjectREFR* apTarget, BSString* apText);
    static void Activate(Actor* apRider, TESObjectREFR* apTarget);
    static void Attached(RefrInteraction* apLink);
    static uint64_t Detach(RefrInteraction* apLink, bool aFlag, Engine::SignatureOf<41539>* apOriginal);
    static uint32_t SeatRider(RefrInteraction* apLink, Actor** apRider, Actor** apHorse,
                              Engine::SignatureOf<40358>* apOriginal);
    static uint32_t SeatResult(RefrInteraction* apLink, bool aQueued, Engine::SignatureOf<40353>* apOriginal);
    static void Controller(const uint32_t* apRider, const uint32_t* apHorse, NiAVObject* apRoot,
                           NiTimeController* apController);
    [[nodiscard]] static bool IsSyncController(NiTimeController& aController);
    static void Graphs(BSAnimationGraphManager* apHorse, BSAnimationGraphManager** apRider,
                       GameArray<BSAnimationGraphChannel*>* apChannels, bool aAttached);
    [[nodiscard]] static bool Read();
    [[nodiscard]] bool FinishRetirements();
    static void Done();

  private:
    [[nodiscard]] Actor* LocalRider(const ActorKey& aRider) const;
    ActorCopies& m_copies;
    ActorAnimation& m_animation;
    std::shared_ptr<RideState> m_state;
    std::vector<std::shared_ptr<RideState>> m_retiring;
};
} // namespace Coop::Native
