#pragma once
#include <array>
#include <holders/rules/Transfer.h>

namespace Coop
{
[[nodiscard]] HolderStack ClassifyHolderStack(const StackKey& aItem);
[[nodiscard]] bool AllowHolderWrite(const HolderTarget& aTarget, const StackKey& aItem, int32_t aDelta, bool aPlayer);
[[nodiscard]] bool CanShowProvider(bool aDead, bool aDisabled);
[[nodiscard]] SelectionStep SelectTransfer(const SelectionFacts& aSeen);
enum class LootAction : uint8_t
{
    Suppress,
    Native,
    Observe
};
[[nodiscard]] LootAction LootRoll(LootWorld aWorld, LootOwner aOwner, LootStep aStep, bool aPlaying);
[[nodiscard]] SelectionStep SelectTrade(bool aPlaying, bool aControl);

struct MenuChange
{
    bool evict{};
    bool send{};
    bool shop{};
    bool waitList{};
};
[[nodiscard]] MenuChange ChangeMenu(const std::optional<HolderTarget>& aOpen,
                                    const std::optional<HolderTarget>& aTarget, bool aList, bool aBarter);
[[nodiscard]] bool GiftList(uint64_t aTicket, const std::optional<GiftWindow>& aWindow);
[[nodiscard]] bool NewHolderLife(ActorLife aLocal, ActorLife aLife);
[[nodiscard]] bool LostSelection(const std::optional<HolderMove>& aMove, bool aUnreadable);

struct HolderRemoval
{
    bool refresh{};
    std::optional<HolderId> retire;
    bool close{};
};
[[nodiscard]] HolderRemoval RetireHolder(HolderId aId, const std::optional<HolderTarget>& aOpen);
[[nodiscard]] HolderRemoval ChestChange(const ObjectReport& aState, const CopyView& aView,
                                        const std::optional<HolderTarget>& aOpen);
[[nodiscard]] bool AcceptList(ActionId aCurrent, ActionId aReceived);
[[nodiscard]] bool ListedHolder(bool aList, const std::optional<HolderTarget>& aOpen, HolderId aId);

enum class HolderMenuStep : uint8_t
{
    Open,
    Read,
    Wait,
    Gone,
    Refuse,
    Stale,
    Gift,
    Submit,
    Barter
};
struct MenuPlan
{
    HolderMenuStep step{};
    std::optional<HolderTarget> target;
};
[[nodiscard]] MenuPlan PlanMenu(HolderMenu aMenu, bool aUnreadable, const std::optional<HolderMove>& aMove,
                                bool aBarter, std::optional<HolderTarget> aTarget,
                                const std::optional<HolderTarget>& aOpen, uint64_t aOpening, ActionId aRevision);
[[nodiscard]] MenuPlan ResolveOpening(const HolderTarget& aTarget, const std::optional<HolderRead>& aRead);

enum class ReplicaStep : uint8_t
{
    Skip,
    Pending,
    Listed,
    Reconcile
};
[[nodiscard]] bool VisibleHolder(HolderId aId, const std::optional<HolderTarget>& aChest,
                                 const std::optional<HolderTarget>& aOpen, const CopyView& aView);
[[nodiscard]] bool ForgetHolder(HolderId aId, const std::optional<HolderTarget>& aChest,
                                const std::optional<HolderTarget>& aOpen, const CopyView& aView, bool aDirty);
[[nodiscard]] ReplicaStep PlanReplica(HolderId aId, const std::optional<HolderTarget>& aTarget, bool aDirty,
                                      const std::optional<ActorKey>& aBinding, bool aChanged,
                                      const std::optional<HolderTarget>& aOpen, bool aList, uint64_t aPending);

enum class ReconcileStep : uint8_t
{
    Retry,
    Stop,
    Refuse,
    Edit,
    Check
};
[[nodiscard]] bool PrepareReplica(HolderId aId);
[[nodiscard]] ReconcileStep BeginReconcile(const std::optional<HolderRead>& aRead, HolderTarget aTarget, bool aListed,
                                           const std::optional<HolderTarget>& aOpen);
struct ReconcileResult
{
    ReconcileStep step{};
    bool remember{};
    bool dirty{};
};
[[nodiscard]] ReconcileStep ContinueReconcile(const std::optional<HolderEdit>& aEdit, bool aListed,
                                              const std::optional<HolderEdit>& aSubmitted, unsigned aEdits);
[[nodiscard]] ReconcileResult ResolveReconcile(const HolderEdit& aEdit, bool aListed, const HolderRead& aBefore,
                                               const std::optional<HolderRead>& aAfter);
struct LootCheck
{
    unsigned attempts{};
    bool retry{};
    bool ready{};
    std::optional<LootMismatch> report;
};
[[nodiscard]] LootCheck CheckLoot(HolderId aId, const HolderRead& aSeen, const Bag& aWanted, unsigned aAttempts);

[[nodiscard]] bool TryBinding(bool aPlaying, bool aEarlier);
[[nodiscard]] std::optional<ItemId> BoundResult(const HolderMove& aMove, const std::optional<HolderRead>& aAfter);
enum class MenuNotice : uint8_t
{
    Barter,
    Holder
};
struct MenuFinish
{
    bool showGift{};
    std::array<MenuNotice, 2> notices{};
};
[[nodiscard]] MenuFinish FinishMenu(size_t aQueued);

struct TradeReply
{
    std::optional<Reason> refusal;
    std::optional<float> speech;
};
[[nodiscard]] TradeReply ResolveTrade(const BarterResult& aResult, uint64_t aOpening, std::optional<float> aAward);
enum class ShopStep : uint8_t
{
    Ignore,
    Close,
    Revise,
    Show
};
[[nodiscard]] ShopStep ReceiveShop(const ShopView& aShop, uint64_t aOpening, const std::optional<HolderTarget>& aOpen,
                                   ActionId aRevision, const CopyView& aView);

enum class GiftNoticeStep : uint8_t
{
    Ignore,
    Cancel,
    CancelNext,
    Open,
    Queue,
    Finish
};
[[nodiscard]] GiftNoticeStep ReceiveGift(const GiftOffer& aOffer, uint64_t aLast,
                                         const std::optional<GiftWindow>& aWindow, bool aPort);
struct GiftPlan
{
    GiftAction action{};
    bool releaseList{};
    bool complete{};
    std::optional<GiftOffer> next;
};
[[nodiscard]] GiftPlan PresentGift(const GiftWindow& aWindow, const std::optional<HolderTarget>& aTarget,
                                   const std::optional<HolderTarget>& aOpen, uint64_t aList, bool aReady, bool aVisible,
                                   uint64_t aNow);
[[nodiscard]] std::optional<uint32_t> GiftStock(const std::optional<HolderRead>& aLocal);
[[nodiscard]] bool CloseGiftOnExit(const std::optional<GiftWindow>& aWindow, bool aReplaced);
} // namespace Coop
