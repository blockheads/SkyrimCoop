#pragma once
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <deque>
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>
#include <party/PaymentTypes.h>
#include <set>
#include <span>

namespace Coop
{
class Inventory;
struct SavedInventory;
class HostInventory
{
  public:
    explicit HostInventory(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    void InterruptOffers(GameLoop);
    void Restock(OfferKey aKey, int32_t aCount, int32_t aTill);
    void Quote(PlayerId aPlayer, OfferKey aKey, Prices aPrices);
    [[nodiscard]] int64_t QuantityFor(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const;
    void Charge(PlayerId aPicker, ItemId aItem, int64_t aRequest, const QuantityContext& aContext);
    // After validating the holder request against the host's current list. True consumes the request,
    // including a refusal. Never follow a bound take with an ordinary withdrawal.
    [[nodiscard]] bool TakeBound(PlayerId aFinder, ActorLife aActor, SubjectId aSource, const StackKey& aActual);
    void RegisterAlias(const AliasStack& aList);
    void AliasChanged(SubjectId aStack);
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
    [[nodiscard]] int64_t CountItem(PlayerId aPlayer, ItemId aItem) const;
    [[nodiscard]] int32_t CountStack(PlayerId aPlayer, const StackKey& aItem) const;

    void Join(GameLoop, PlayerId aPlayer, Taker aTaker, Bag aBag, BagSource aSource);
    [[nodiscard]] SavedInventory Snapshot(GameLoop) const;
    // Changes to a player's body or bag invalidate the host's published character records.
    [[nodiscard]] uint64_t RosterVersion() const
    {
        return m_roster.Version();
    }
    [[nodiscard]] bool Accounted(GameLoop, const Inventory& aLocal) const;
    void Restore(GameLoop, const SavedInventory& aInventory);
    void RestoreDrops(GameLoop, const SavedInventory& aInventory);
    void SetPlayer(GameLoop, PlayerId aPlayer, Taker aTaker);
    void Leave(GameLoop, PlayerId aPlayer);
    void OnRequest(GameLoop, PlayerId aSender, const RequestMessage& aMessage, Inventory& aLocal,
                   bool aDragging = false);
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
    // Bag edits and new image references invalidate cached records. Poses, grips and offers live outside them.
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
        void ImageChanged()
        {
            ++m_version;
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
    [[nodiscard]] int64_t Spendable(PlayerId aPlayer, ItemId aItem) const;
    [[nodiscard]] std::vector<Holding> Payers(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const;
    void Debit(PlayerId aPlayer, ItemId aItem, int64_t aCount);
    friend class Inventory;
    void Complete(bool aReadersFinished, const std::set<ItemId>& aChanged);
    void BetweenFrames(Inventory& aLocal);
    void WriteSnapshot(PlayerId aRecipient);
    void OnTake(PlayerId aSender, const Take& aTap, Inventory& aLocal);
    [[nodiscard]] bool PendingPickup(SubjectId aObject) const;
    void OnGrab(PlayerId aSender, const Grab& aGrab, Inventory& aLocal, bool aDragging);
    void OnRelease(PlayerId aSender, const Release& aRelease);
    void Drop(PlayerId aPlayer);
    void ReserveDrop(PlayerId aPlayer, const Report& aReport, int32_t aAccepted);
    void PublishDrops(Inventory& aLocal);
    void RememberImage(SubjectId aObject, uint32_t aForm);
    [[nodiscard]] std::optional<LooseItem> Inspect(SubjectId aObject, const LooseItem* apKnown, Inventory& aLocal) const;
    void Change(PlayerId aPlayer, const Amount& aAmount);

    void OnTrade(PlayerId aSender, const Trade& aTrade);
    void OnAliasEdit(PlayerId aSender, const ObservedAlias& aReport);
    void OnReport(PlayerId aSender, const Report& aReport);
    std::vector<PlayerId> m_order;
    struct Listing
    {
        int32_t count{};
        uint64_t revision{};
        std::map<PlayerId, Prices> quotes;
        [[nodiscard]] Stock Offer(OfferKey aKey, Prices aPrices) const;
    };
    [[nodiscard]] std::optional<Stock> OfferFor(PlayerId aPlayer, OfferKey aKey) const;
    void SendOffers(OfferKey aKey, const Listing& aListing);
    std::map<OfferKey, Listing> m_stock;
    std::map<SubjectId, int32_t> m_tills;
    std::map<PlayerId, uint64_t> m_reports;
    void OnAlias(PlayerId aSender, const AliasTake& aRequest);
    struct Transfer
    {
        AliasWork work;
        AliasStep step{AliasStep::Ready};
        std::deque<std::pair<PlayerId, AliasTake>> waiting;
    };
    [[nodiscard]] bool EligibleMove(const AliasMove& aMove) const;
    void Finish(SubjectId aStack);
    HostOutput m_out;
    PlayerId m_host;
    std::vector<ItemId> m_keys;
    std::deque<Tuition> m_payments;
    struct GoldChanges
    {
        int64_t reported{}, paid{};
    };
    std::map<PlayerId, GoldChanges> m_gold;
    std::map<SubjectId, AliasStack> m_aliases;
    std::map<SubjectId, Transfer> m_pending;
    Posted<SubjectId> m_changed;
    Roster m_roster;
    std::map<SubjectId, LooseItem> m_objects;
    std::vector<LooseItem> m_drops;
    std::map<SubjectId, uint32_t> m_images;
    std::map<PlayerId, HostHand> m_hands;
};
} // namespace Coop
