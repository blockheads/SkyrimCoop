#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <deque>
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>
#include <optional>
#include <party/rules/Payment.h>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace Coop
{
class Inventory;
struct SavedInventory;
struct TakeResult
{
    Taken taken;
    std::optional<std::string> keyName;
};

class HostInventory
{
  public:
    explicit HostInventory(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    [[nodiscard]] int64_t QuantityFor(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const;
    void Charge(PlayerId aPicker, ItemId aItem, int64_t aRequest, const QuantityContext& aContext);
    void ScriptCharge(PlayerId aPicker, ItemId aItem, uint32_t aCount, const QuantityContext& aContext, bool aWorld);

    void Place(LooseItem aItem);
    void Spawn(GameLoop, const GroundStack& aStack);
    [[nodiscard]] const Taker* FindPlayer(PlayerId aPlayer) const;
    [[nodiscard]] const LooseItem* Object(SubjectId aObject) const;
    [[nodiscard]] bool CarryingObject(PlayerId aPlayer) const;
    [[nodiscard]] const Tuition* NextPayment(GameLoop) const
    {
        return m_payments.empty() ? nullptr : &m_payments.front();
    }
    void Paid(GameLoop)
    {
        m_payments.pop_front();
    }
    [[nodiscard]] std::vector<ItemId> TakeKeys(GameLoop);
    [[nodiscard]] std::vector<Holding> TakeSpending(GameLoop);

    [[nodiscard]] std::span<const PlayerId> JoinOrder() const
    {
        return m_order;
    }
    [[nodiscard]] const Taker& Player(PlayerId aPlayer) const
    {
        return m_roster.Read().at(aPlayer).player;
    }
    [[nodiscard]] const Bag& Contents(PlayerId aPlayer) const
    {
        return m_roster.Read().at(aPlayer).bag;
    }
    [[nodiscard]] int64_t CountItem(PlayerId aPlayer, ItemId aItem, ItemScope aScope = ItemScope::Owned) const;
    [[nodiscard]] int32_t CountStack(PlayerId aPlayer, const StackKey& aItem) const;

    void Join(GameLoop, PlayerId aPlayer, Taker aTaker, Bag aBag, BagSource aSource);
    [[nodiscard]] SavedInventory Snapshot(GameLoop, InventoryImage aImage) const;
    [[nodiscard]] std::optional<Pose> HeldDropPose(GameLoop, PlayerId aPlayer) const;
    [[nodiscard]] bool CanReuseLoadedDrops(GameLoop) const
    {
        return m_loadedDropsIntact;
    }
    // A floor change affects the party save without changing the bags read by scripts.
    [[nodiscard]] uint64_t SaveVersion() const
    {
        // Both counters only advance within this host world.
        return m_roster.Version() + m_dropVersion;
    }
    [[nodiscard]] uint64_t RosterVersion() const
    {
        return m_roster.Version();
    }
    [[nodiscard]] bool Accounted(GameLoop, const Inventory& aLocal) const;
    void RestoreDrops(GameLoop, const SavedInventory& aInventory);
    void SetPlayer(GameLoop, PlayerId aPlayer, Taker aTaker);
    void Leave(GameLoop, PlayerId aPlayer);
    [[nodiscard]] bool ScriptAnswers(PlayerId aSender, const Take& aTap, const Inventory& aLocal) const;
    [[nodiscard]] std::optional<TakeResult> OnTake(GameLoop, PlayerId aSender, const Take& aTap, Inventory& aLocal,
                                                   bool aBought = false);
    // What a shop could hand over now, without its owner. Nothing that is held, bound or already being taken.
    [[nodiscard]] std::optional<Quantity> ForSale(GameLoop, SubjectId aObject, Inventory& aLocal) const;
    void OnAliasEdit(PlayerId aSender, const ObservedAlias& aReport);
    void OnReport(PlayerId aSender, const Report& aReport);
    void OnGrab(PlayerId aSender, const Grab& aGrab, Inventory& aLocal, bool aDragging, uint64_t aNow);
    void OnScriptGrab(PlayerId aSender, const ScriptGrab& aGrab);
    void OnRelease(PlayerId aSender, const Release& aRelease);
    void OnPose(PlayerId aSender, const Pose& aPose, uint64_t aNow);
    void ExpireHands(uint64_t aNow);
    void Moving(SubjectId aId, ActionId aAction);
    void Transferred(GameLoop, PlayerId aPlayer, const Amount& aAmount, Inventory& aLocal, PlayerId aOther);
    void BoughtOrSold(GameLoop, PlayerId aPlayer, std::span<const Amount> aAmounts)
    {
        for (const auto& amount : aAmounts)
        {
            Change(aPlayer, amount);
            if (amount.item.base == kGold && amount.delta < 0)
                m_gold[aPlayer].paid -= amount.delta;
        }
    }
    void Reward(GameLoop, PlayerId aPlayer, const Amount& aCredit, bool aDress = false);

  private:
    struct PlayerRow
    {
        Taker player;
        Bag bag;
    };
    class Roster
    {
      public:
        using Rows = std::map<PlayerId, PlayerRow>;
        [[nodiscard]] const Rows& Read() const
        {
            return m_rows;
        }
        [[nodiscard]] Rows& Edit()
        {
            ++m_version;
            return m_rows;
        }
        [[nodiscard]] uint64_t Version() const
        {
            return m_version;
        }

      private:
        Rows m_rows;
        uint64_t m_version{};
    };

    [[nodiscard]] const Bag* FindBag(PlayerId aPlayer) const;
    [[nodiscard]] std::vector<Holding> Payers(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const;
    void Debit(PlayerId aPlayer, ItemId aItem, int64_t aCount);
    friend class Inventory;
    [[nodiscard]] std::vector<Taken> Complete(bool aReadersFinished, const std::set<ItemId>& aChanged,
                                              std::span<const SubjectId> aAppeared);
    void BetweenFrames(Inventory& aLocal);
    // The host's own pick of a placed leveled item, for every game (NotifyPlacedRoll).
    void PublishRoll(const PlacedRoll& aRoll);
    void WriteSnapshot(PlayerId aRecipient);
    [[nodiscard]] bool PendingPickup(SubjectId aObject) const;
    void Drop(PlayerId aPlayer, bool aReleased = false);
    [[nodiscard]] SubjectId NewDrop();
    void ReserveDrop(PlayerId aPlayer, const Report& aReport, int32_t aAccepted);
    void PublishDrops(Inventory& aLocal);
    void RetireMissingDrops(Inventory& aLocal);
    void Retire(LooseItem& aItem);
    // Its game deleted a placed item without a pickup: it leaves every game.
    void Deleted(const LooseItem& aItem);
    void RememberImage(SubjectId aObject, uint32_t aForm);
    void Consume(LooseItem& aItem);
    void ForgetImage(LooseItem& aItem);
    [[nodiscard]] bool HasUnplacedPose(const LooseItem& aItem) const;
    void ClearPose(LooseItem& aItem);
    [[nodiscard]] std::optional<LooseItem> Inspect(SubjectId aObject, const LooseItem* apKnown, Inventory& aLocal) const;
    void Change(PlayerId aPlayer, const Amount& aAmount);

    std::vector<PlayerId> m_order;
    std::map<PlayerId, uint64_t> m_reports;
    struct Transfer
    {
        AliasWork work;
        AliasStep step{AliasStep::Ready};
    };
    [[nodiscard]] bool EligibleMove(const AliasMove& aMove) const;
    [[nodiscard]] std::optional<Taken> Finish(SubjectId aStack);
    HostOutput m_out;
    PlayerId m_host;
    std::vector<ItemId> m_keys;
    std::vector<SubjectId> m_grabbed;
    std::deque<Tuition> m_payments;
    struct GoldChanges
    {
        int64_t reported{}, paid{};
    };
    std::map<PlayerId, GoldChanges> m_gold;
    std::map<SubjectId, Transfer> m_pending;
    Roster m_roster;
    std::map<SubjectId, LooseItem> m_objects;
    std::vector<LooseItem> m_drops;
    std::map<SubjectId, uint32_t> m_images;
    uint64_t m_dropVersion{};
    bool m_loadedDropsIntact{true};
    std::map<PlayerId, HostHand> m_hands;
};
} // namespace Coop
