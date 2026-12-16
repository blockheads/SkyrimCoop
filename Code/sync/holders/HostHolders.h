#pragma once
#include <Values/WorldSave.h>
#include <algorithm>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <cstddef>
#include <deque>
#include <holders/HolderPort.h>
#include <holders/rules/Orders.h>
#include <party/PaymentTypes.h>
#include <string>
#include <variant>
#include <vector>

namespace Coop
{
struct HolderResult
{
    bool waiting{};
    std::optional<Amount> amount;
    std::vector<Amount> purchase;
    std::optional<HolderTarget> source;
    ItemId owner{};
    HolderAction action{};
    PlayerId other{};
    std::optional<ScriptDebit> debit;
    std::optional<Gift> gift;
    std::optional<GiftProgress> selection;
    std::string refusal;
};

class HostHolders
{
  public:
    HostHolders(Session& aSession, HolderPort* apPort) : m_out(aSession), m_host(aSession.Local()), m_pPort(apPort)
    {
    }
    void Request(GameLoop, PlayerId aSender, const HolderRequest& aRequest);
    void Script(GameLoop, const ScriptAction& aMove, std::optional<Operation> aCharge);
    // A completed VM job cannot be replayed from a save, even if waiting behind a menu press.
    [[nodiscard]] bool Settled() const
    {
        return HoldersSettled(m_pending, m_returns.size());
    }
    [[nodiscard]] const HolderOrder* Next(GameLoop) const
    {
        return NextHolder(m_pending.size(), m_returns.size()) == HolderQueue::Order ? &m_pending.front() : nullptr;
    }
    [[nodiscard]] HolderResult Apply(GameLoop, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                     std::span<const ActorSource> aSources, const Bag* apOther, uint64_t aNow,
                                     const CreatedContainers& aCreated, const std::optional<GiftOffer>& aOffer);
    [[nodiscard]] bool PayTrainer(GameLoop, const Tuition& aPayment, const ActorRole* apRole,
                                  std::span<const ActorSource> aSources);
    // Credit one stack, returning the observed increase, or no result while a reader holds the list.
    [[nodiscard]] std::optional<int32_t> Deposit(GameLoop, const HolderTarget& aTarget, StackKey aItem, int32_t aCount);
    void Refresh(GameLoop, const std::set<uint32_t>& aChanged);
    void Created(GameLoop, ObjectId aId, std::optional<ObjectAddress> aHere, bool aAfterRest = false);
    void InterruptMenus(GameLoop);
    void Leave(GameLoop, PlayerId aPlayer);
    void Retire(GameLoop, ActorLife aBody);

  private:
    [[nodiscard]] bool ServeChestDuringGift(const GiftOffer& aOffer);
    [[nodiscard]] HolderResult BlockedScript(ScriptMove& aMove, HolderBlock aReason, uint64_t aNow);
    [[nodiscard]] HolderResult ApplyScript(ScriptMove& aMove, const Taker& aPlayer, const Bag& aBag,
                                           const ActorRole* apRole, std::span<const ActorSource> aSources,
                                           const Bag* apOther, uint64_t aNow);
    struct Return
    {
        HolderTarget target;
        HolderEdit edit;
    };
    std::map<PlayerId, Storefront> m_shops;
    std::vector<Return> m_returns;
    uint32_t m_missingStock{};
    TrainerDeposit m_fee;
    [[nodiscard]] HolderResult MoveBinding(PlayerId aSender, const HolderTarget& aTarget, const HolderMove& aMove,
                                           ItemId aOwner, const std::optional<GiftOffer>& aOffer);
    [[nodiscard]] HolderResult Barter(const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                      std::span<const ActorSource> aSources);
    [[nodiscard]] std::optional<ShopStock> ReadShop(Storefront& aShop, bool aOpening);
    void PublishShop(PlayerId aPlayer, Storefront& aShop, ShopStock aStock);
    void StockChanged(const Storefront& aShop);
    void RefreshShops(const std::set<uint32_t>& aChanged);
    void ReturnStock();
    struct Watched
    {
        HolderTarget target;
        HolderContents contents;
        bool refresh{};
        bool changed{};
        std::map<PlayerId, OpenHolder> viewers;
        bool initialRoll{};
        bool afterRest{};
    };
    void Close(PlayerId aPlayer);
    Watched& Remember(HolderTarget aTarget, HolderRead aRead, PlayerId aReply = {});
    HostOutput m_out;
    PlayerId m_host;
    HolderPort* m_pPort;
    std::deque<HolderOrder> m_pending;
    std::map<PlayerId, uint64_t> m_last;
    std::map<HolderId, Watched> m_watched;
};
} // namespace Coop
