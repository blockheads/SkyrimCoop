#pragma once
#include <Values/WorldSave.h>
#include <algorithm>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <cstddef>
#include <deque>
#include <functional>
#include <holders/HolderPort.h>
#include <holders/rules/Transfer.h>
#include <party/PaymentTypes.h>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace Coop
{
struct StockEdit;

struct ScriptMove
{
    ScriptAction action;
    uint32_t handle{};
    std::vector<Amount> parts;
    std::size_t next{};
    std::optional<uint64_t> waitingSince;
};

struct ScriptDebit
{
    PlayerId picker;
    Operation source;
    ItemId item;
    uint32_t count;
    WatchedItem watch;
    bool world{};
};

struct HolderOrder
{
    PlayerId sender{};
    std::variant<HolderRequest, ScriptMove, ScriptDebit> request;
    bool credited{};

    [[nodiscard]] bool GiftRequest() const
    {
        const auto* menu = std::get_if<HolderRequest>(&request);
        return menu && (menu->gift || (menu->move && menu->move->action.gift));
    }
    [[nodiscard]] SubjectId Target() const
    {
        if (const auto* move = std::get_if<ScriptMove>(&request))
            return move->action.target.actor;
        const auto* menu = std::get_if<HolderRequest>(&request);
        return menu ? menu->holder.object : SubjectId{};
    }
};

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

// Loose items for sale lie in the world. Its pickup hands one to a single player.
struct ShopFloor
{
    std::function<std::optional<Quantity>(SubjectId)> offered;
    std::function<bool(SubjectId, const Quantity&)> take;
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
        return m_returns.empty() && std::ranges::none_of(m_pending, [](const HolderOrder& aOrder) {
                   return aOrder.credited || !std::holds_alternative<HolderRequest>(aOrder.request);
               });
    }
    [[nodiscard]] const HolderOrder* Next(GameLoop) const
    {
        return m_pending.empty() || !m_returns.empty() ? nullptr : &m_pending.front();
    }
    [[nodiscard]] HolderResult Apply(GameLoop, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                     std::span<const ActorSource> aSources, const Bag* apOther, uint64_t aNow,
                                     const CreatedContainers& aCreated, const std::optional<GiftOffer>& aOffer,
                                     const ShopFloor& aFloor);
    [[nodiscard]] bool PayTrainer(GameLoop, const Tuition& aPayment, const ActorRole* apRole,
                                  std::span<const ActorSource> aSources);
    // Credit one stack, returning the observed increase, or no result while a reader holds the list.
    [[nodiscard]] std::optional<int32_t> Deposit(GameLoop, const HolderTarget& aTarget, StackKey aItem, int32_t aCount);
    void Refresh(GameLoop, const std::set<uint32_t>& aChanged);
    void Created(GameLoop, ObjectId aId, std::optional<ObjectAddress> aHere, bool aAfterRest = false);
    // The host rolled a placed container: its contents go to every game once (a guest never rolls one).
    void Rolled(GameLoop, uint32_t aForm);
    void Join(GameLoop aLoop);
    void InterruptMenus(GameLoop);
    void Leave(GameLoop, PlayerId aPlayer);
    void Retire(GameLoop, ActorLife aBody);

  private:
    [[nodiscard]] bool ServeChestDuringGift(const GiftOffer& aOffer);
    [[nodiscard]] HolderResult BlockedScript(ScriptMove& aMove, HolderBlock aReason, uint64_t aNow);
    [[nodiscard]] HolderResult ApplyScript(ScriptMove& aMove, const Taker& aPlayer, const Bag& aBag,
                                           const ActorRole* apRole, std::span<const ActorSource> aSources,
                                           const Bag* apOther, uint64_t aNow);
    struct Storefront
    {
        ActorLife customer;
        HolderTarget merchant;
        HolderTarget chest;
        ShopView view;
        bool refresh{};
    };
    struct Return
    {
        HolderTarget target;
        HolderEdit edit;
    };
    std::map<PlayerId, Storefront> m_shops;
    std::vector<Return> m_returns;
    uint32_t m_missingStock{};
    struct Payment
    {
        uint32_t missing{};
        int32_t submitted{};
    };
    Payment m_fee;
    [[nodiscard]] HolderResult MoveBinding(PlayerId aSender, const HolderTarget& aTarget, const HolderMove& aMove,
                                           ItemId aOwner, const std::optional<GiftOffer>& aOffer);
    [[nodiscard]] HolderResult Barter(const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                      std::span<const ActorSource> aSources, const ShopFloor& aFloor);
    [[nodiscard]] HolderResult EnterShop(PlayerId aSender, const HolderRequest& aRequest,
                                         const HolderTarget& aMerchant);
    [[nodiscard]] HolderResult Trade(PlayerId aSender, const HolderRequest& aRequest, const HolderTarget& aMerchant,
                                     const Bag& aBag, const ShopFloor& aFloor);
    // Whether every list moved in full. No result: a menu reader holds the first one.
    [[nodiscard]] std::optional<bool> Exchange(const Storefront& aShop, const ShopStock& aStock,
                                               std::vector<StockEdit> aWrites);
    // Answers this order's press, or its refusal, and goes on to the next order.
    HolderResult EndBarter(std::optional<Reason> aReason = {});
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
        std::set<PlayerId> takers; // Players whose own press changed it since the last refresh.
        bool initialRoll{};
        bool placedRoll{}; // initialRoll of a placed container: NotifyHolderRoll, which a closed copy takes.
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
