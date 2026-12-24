#pragma once
#include <atomic>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Posted.h>
#include <deque>
#include <inventory/InventoryPort.h>
#include <inventory/ObjectTypes.h>
#include <memory>
#include <set>
#include <span>
#include <vector>

struct NotifyMessage;
namespace Coop
{
class Session;
class HostInventory;
class Inventory
{
  public:
    Inventory(Session& aSession, PlaybackClock& aClock, InventoryPort& aPort, ActorLife aActor);
    bool PickUp(SubjectId aObject);
    // Skyrim raises OnGrab before it tests the body, so a grab it drops at once is never seen in the hand.
    void Grabbed(SubjectId aObject);
    void StackChanged(ItemId aBase);
    void Dropped(NativeDrop aRef);
    // Tempering, poisoning and renaming can edit lists without a container event.
    void ReviewBag()
    {
        m_review = true;
    }
    // The character is already in the world. Reconcile changes made during admission once readers leave.
    void ResumeLocal(const Bag& aIntroduced, const Bag& aCurrent);
    // Worker callbacks only post observations. Commands run on the gameplay thread.
    void Appeared(WorldId aWorld, SubjectId aObject);
    // This game picked a placed leveled item's base (PickLeveledBase 20232 marks CHANGE_REFR_BASEOBJECT).
    void PlacedPicked(SubjectId aObject);
    // Skyrim deleted a placed item in this game (TESForm::SetDelete 14636): a script or an NPC took it.
    void PlacedDeleted(const LooseItem& aItem);
    // TESCellFullyLoadedEvent (19146): unscripted placed items never raise TESObjectLoadedEvent (19731).
    void CellLoaded();
    void ReadersFinished();

    void LetGo(const Pose& aRest);
    void Applied(const Amount& aAmount);
    void Trained(ActorLife aTrainer, int32_t aPaid);
    [[nodiscard]] std::shared_ptr<const InventoryView> Status() const
    {
        return m_published.load();
    }

    void InstallBag(GameLoop, const Bag& aSelected, const Bag& aLoaded);
    [[nodiscard]] bool Settled(GameLoop) const;
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void Publish(GameLoop);
    // Another game's held items, on its writer's clock (PlaybackClock).
    void PlayHeld(GameLoop, uint64_t aNow);
    void Unpublish(GameLoop)
    {
        m_published.store(nullptr);
    }
    // Only the host returns new binding receipts. A guest applying a mirror never reports a find.
    [[nodiscard]] std::vector<Taken> Complete(GameLoop, HostInventory* apHost);
    void BetweenFrames(GameLoop, HostInventory* apHost, uint64_t aNow);

  private:
    friend class HostInventory;
    [[nodiscard]] std::optional<LooseItem> InspectLoose(SubjectId aObject)
    {
        return m_port.InspectLoose(aObject);
    }
    [[nodiscard]] AliasObservation Transfer(const AliasWork& aWork);
    [[nodiscard]] AliasObservation PickUpAlias(const AliasWork& aWork);
    void MirrorAliases();
    void EditAliases();
    void SetCount(const Quantity& aStack);
    void SendHeld(const Pose& aPose);
    void SendEarly(const LooseItem& aGranted);
    void ObserveHand(uint64_t aNow);
    void Sample(SubjectId aObject, GripPort& aPort, uint64_t aNow);
    void Released(SubjectId aObject, GripPort& aPort, uint64_t aNow);
    void OnObject(const LooseItem& aItem);
    FollowUp MatchRoll(SubjectId aObject, const RollCorrection& aRoll);
    void OnTaken(const Taken& aTaken);
    FollowUp Collect(SubjectId aObject, const CollectStack& aPickup, LocalObject aSeen);
    void ReadBack(ItemId aBase);
    void PresentObjects();
    FollowUp Present(SubjectId aObject, ObjectStep& aStep);
    void Refused(const Unavailable& aRefusal);
    void WakeObjects(bool aReadersFinished, bool aCellLoaded, std::span<const SubjectId> aAppeared);
    bool Collecting(ItemId aBase) const;
    void RefreshStacks();
    void ObserveChanges(ItemId aBase, const Bag& aCurrent);
    void ReportChange(const Amount& aAmount, std::optional<ActorLife> aTrainer, std::optional<DropSite> aDrop);
    DropRead InstallDrop(const LooseItem& aItem);
    void PresentDrops(HostInventory* apHost);
    void Transferred(const Amount& aAmount);
    void AccountLocal(const StackKey& aItem, int32_t aDelta);
    void AdjustStacks();
    void DressPlayer();
    Session& m_session;
    PlaybackClock& m_clock;
    InventoryPort& m_port;
    ActorLife m_actor;
    InventoryView m_view;
    std::atomic<std::shared_ptr<const InventoryView>> m_published{std::make_shared<const InventoryView>(m_view)};
    std::optional<NativeGrip> m_hand;
    std::optional<Pose> m_sample;
    std::optional<EarlyHold> m_early;
    std::map<SubjectId, HeldPlay> m_held; // Other games' holds, played on their writers' clocks.
    uint64_t m_sentAt{};
    uint64_t m_handFrame{}; // The last frame that read the hand.
    uint64_t m_number{};
    uint64_t m_change{};
    std::map<SubjectId, ObjectWork> m_objects;
    // An original pickup can change several keys of one base (for example equipping the new item).
    std::map<ItemId, Bag> m_readbacks;
    std::set<ItemId> m_changed;
    std::set<SubjectId> m_picks; // Placed leveled items this game picked since the last frame.
    std::vector<LooseItem> m_deleted; // Placed items this game flagged as deleted since the last frame.
    std::map<SubjectId, ItemId> m_hostPicks; // The host's last pick of each, for a guest's own later pick.
    void ArmHostPick(SubjectId aObject);
    struct Original
    {
        NativeDrop ref;
        GroundStack ground;
        std::optional<Reason> failure;
    };
    std::deque<AliasEdit> m_edits;
    std::deque<ItemId> m_clothes;
    std::deque<Tuition> m_lessons;
    std::map<NativeDrop, GroundStack> m_dropped;
    std::map<uint64_t, Original> m_originals;
    std::map<SubjectId, LooseItem> m_landings;
    std::map<StackKey, PendingAdjustment> m_adjustments;
    struct MirrorMove
    {
        AliasMove move;
        AliasStep step{AliasStep::Ready};
    };
    std::map<SubjectId, MirrorMove> m_mirrors;
    std::set<StackKey> m_marks;
    std::optional<Amount> m_echo;
    bool m_review{};
    bool m_presenting{};
    bool m_dirty{};
    std::atomic<bool> m_readersFinished;
    std::atomic<bool> m_cellLoaded;
    Posted<SubjectId> m_appeared;
};
} // namespace Coop
