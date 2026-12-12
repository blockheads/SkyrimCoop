#pragma once
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <deque>
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>
#include <party/PaymentTypes.h>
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
    void Restock(OfferKey aKey, int32_t aCount, int32_t aTill);
    void Quote(PlayerId aPlayer, OfferKey aKey, Prices aPrices);
    [[nodiscard]] int64_t QuantityFor(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const;
    void Charge(PlayerId aPicker, ItemId aItem, int64_t aRequest, const QuantityContext& aContext);
    void RegisterAlias(const AliasStack& aList);
    void AliasChanged(SubjectId aStack);

    void Place(LooseItem aItem);

    [[nodiscard]] std::span<const PlayerId> JoinOrder() const
    {
        return m_order;
    }
    [[nodiscard]] const Taker& Player(PlayerId aPlayer) const
    {
        return m_players.at(aPlayer);
    }
    [[nodiscard]] const Bag& Contents(PlayerId aPlayer) const
    {
        return m_bags.at(aPlayer);
    }
    [[nodiscard]] int64_t CountItem(PlayerId aPlayer, ItemId aItem) const;
    [[nodiscard]] int32_t CountStack(PlayerId aPlayer, const StackKey& aItem) const;

    void Join(GameLoop, PlayerId aPlayer, Taker aTaker, Bag aBag, BagSource aSource);
    [[nodiscard]] SavedInventory Snapshot(GameLoop) const;
    // Changes to a player's body or bag invalidate the host's published character records.
    [[nodiscard]] uint64_t RosterVersion() const
    {
        return m_rosterVersion;
    }
    [[nodiscard]] bool Accounted(GameLoop, const Inventory& aLocal) const;
    void Restore(GameLoop, const SavedInventory& aInventory);
    void SetPlayer(GameLoop, PlayerId aPlayer, Taker aTaker);
    void Leave(GameLoop, PlayerId aPlayer);
    void OnRequest(GameLoop, PlayerId aSender, const RequestMessage& aMessage, Inventory& aLocal);
    void Reward(GameLoop, PlayerId aPlayer, const Amount& aCredit)
    {
        Change(aPlayer, aCredit);
    }

  private:
    [[nodiscard]] int64_t Spendable(PlayerId aPlayer, ItemId aItem) const;
    [[nodiscard]] std::vector<Holding> Payers(PlayerId aPlayer, ItemId aItem, const QuantityContext& aContext) const;
    void Debit(PlayerId aPlayer, ItemId aItem, int64_t aCount);
    friend class Inventory;
    void Complete(bool aReadersFinished);
    void BetweenFrames(Inventory& aLocal);
    void WriteSnapshot(PlayerId aRecipient);
    void OnTake(PlayerId aSender, const Take& aTap, Inventory& aLocal);
    void OnGrab(PlayerId aSender, const Grab& aGrab, Inventory& aLocal);
    void OnRelease(PlayerId aSender, const Release& aRelease);
    void Drop(PlayerId aPlayer);
    void Change(PlayerId aPlayer, const Amount& aAmount);

    void OnTrade(PlayerId aSender, const Trade& aTrade);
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
    std::map<SubjectId, AliasStack> m_aliases;
    std::map<SubjectId, Transfer> m_pending;
    Posted<SubjectId> m_changed;
    std::map<PlayerId, Taker> m_players;
    std::map<PlayerId, Bag> m_bags;
    uint64_t m_rosterVersion{};
    std::map<SubjectId, LooseItem> m_objects;
    std::map<PlayerId, HostHand> m_hands;
};
} // namespace Coop
