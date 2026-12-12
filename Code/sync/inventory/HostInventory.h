#pragma once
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
    [[nodiscard]] int32_t Count(PlayerId aPlayer, const StackKey& aItem) const;

  private:
    friend class Game;
    friend class Inventory;
    void Complete(bool aReadersFinished);
    void BetweenFrames(Inventory& aLocal);
    void Join(PlayerId aPlayer, Taker aTaker, Bag aBag, BagSource aSource);
    void WriteSnapshot(PlayerId aRecipient);
    [[nodiscard]] SavedInventory Snapshot() const;
    [[nodiscard]] bool Accounted(const Inventory& aLocal) const;
    void Restore(const SavedInventory& aInventory);
    void SetPlayer(PlayerId aPlayer, Taker aTaker);
    void Leave(PlayerId aPlayer);
    void OnRequest(PlayerId aSender, const RequestMessage& aMessage, Inventory& aLocal);
    void OnTake(PlayerId aSender, const Take& aTap, Inventory& aLocal);
    void OnGrab(PlayerId aSender, const Grab& aGrab, Inventory& aLocal);
    void OnRelease(PlayerId aSender, const Release& aRelease);
    void Drop(PlayerId aPlayer);
    void Change(PlayerId aPlayer, const Amount& aAmount);

    void OnTrade(PlayerId aSender, const Trade& aTrade);
    void OnReport(PlayerId aSender, const Report& aReport);
    [[nodiscard]] std::vector<Holding> Holdings(ItemId aItem) const;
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
    void Finish(const AliasMove& aMove, AliasStep aStep);
    HostOutput m_out;
    PlayerId m_host;
    std::map<SubjectId, AliasStack> m_aliases;
    std::map<SubjectId, AliasWork> m_pending;
    std::map<SubjectId, std::deque<std::pair<PlayerId, AliasTake>>> m_waiters;
    std::set<SubjectId> m_ready, m_readers, m_uncertain;
    Posted<SubjectId> m_changed;
    std::vector<AliasObservation> m_results;
    bool m_playersChanged{};
    std::map<PlayerId, Taker> m_players;
    std::map<PlayerId, Bag> m_bags;
    std::map<SubjectId, LooseItem> m_objects;
    std::map<PlayerId, SubjectId> m_hands;
};
} // namespace Coop
