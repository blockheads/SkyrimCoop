#pragma once
#include <Values/ScriptActions.h>
#include <copy/CopyTypes.h>
#include <holders/HolderTypes.h>
#include <inventory/InventoryTypes.h>
#include <span>
#include <string_view>
#include <vector>

namespace Coop
{
[[nodiscard]] bool AllowLoot(LootWorld aWorld, LootOwner aOwner, LootStep aStep);
// The host's own roll of a placed container goes to every game: a guest never rolls one, and its prompt says Empty.
[[nodiscard]] bool PublishRoll(LootWorld aWorld, LootOwner aOwner, LootStep aStep);
[[nodiscard]] bool CanSubmitUnmatched(HolderId aHolder, bool aDead);
[[nodiscard]] std::optional<LootMismatch> FirstLootMismatch(const Bag& aLocal, const Bag& aWanted);
[[nodiscard]] inline bool SameLoot(const Bag& aLocal, const Bag& aWanted)
{
    return !FirstLootMismatch(aLocal, aWanted);
}
[[nodiscard]] std::optional<HolderTarget> CreatedTarget(ObjectId aId, std::optional<ObjectAddress> aHere);
[[nodiscard]] std::optional<HolderTarget> HostTarget(HolderId aId, const ActorRole* apRole,
                                                     std::span<const ActorSource> aSources);
[[nodiscard]] std::optional<HolderTarget> LocalTarget(HolderId aId, const CopyView& aView);
// Where a holder's shared contents go on this game, if anywhere yet. Pressed: the menu closed on it after a press, so
// only the same reference takes the result.
struct ContentsTarget
{
    std::optional<HolderTarget> target;
    bool pressed{};
};
[[nodiscard]] ContentsTarget TakesContents(HolderId aId, const CopyView& aView,
                                           const std::optional<HolderTarget>& aShopChest,
                                           const std::optional<HolderTarget>& aOpen,
                                           const std::optional<HolderTarget>& aTook, bool aRolled);
[[nodiscard]] std::optional<HolderTarget> ResolveMenuHolder(HolderMenu aMenu, const CopyView& aView,
                                                            std::span<const ActorSource> aSources);
// A chest's shared contents apply while it is open here, or after its menu closed to the chest this game pressed on.
[[nodiscard]] bool ShowContents(HolderId aId, const std::optional<HolderTarget>& aOpen, const CopyView& aView,
                                const std::optional<HolderTarget>& aTook = {});
// The host sends a chest's new contents to a viewer when they changed or it asks, and to the player whose own
// press changed them even once its menu has closed.
enum class GiftReady : uint8_t
{
    Missing,
    Busy, // Another inventory owns the menu.
    Copy,
    Reading,
    Stock
};
enum class GiftAction : uint8_t
{
    Wait,
    WaitForMenu,
    ReadStock,
    Open,
    Showing,
    Hide,
    Drain,
    Finish
};
[[nodiscard]] GiftAction NextGiftStep(const GiftWindow& aWindow, GiftReady aReady, bool aVisible, uint64_t aNow);
// Only an independent guest chest may pass still-borrowed selections from the same host gift.
enum class GiftQueueStep : uint8_t
{
    Stop,
    SkipSelection,
    ServeChest
};
[[nodiscard]] GiftQueueStep DuringGift(PlayerId aHost, const GiftOffer& aOffer, PlayerId aSender,
                                       const HolderRequest* apRequest, bool aCredited);
[[nodiscard]] bool MatchesGift(const HolderRequest& aRequest, const std::optional<GiftOffer>& aOffer);
[[nodiscard]] std::optional<HolderTarget> GiftTarget(const GiftOffer& aOffer, const CopyView& aView,
                                                     std::span<const ActorSource> aSources);
[[nodiscard]] bool IsGift(HolderAction aAction);
[[nodiscard]] bool SameMenu(const HolderTarget& aTarget, const std::optional<HolderTarget>& aOpen);
[[nodiscard]] std::optional<HolderTarget> RequestedTarget(const HolderRequest& aRequest, const OpenHolder* apOpen,
                                                          const ActorRole* apRole,
                                                          std::span<const ActorSource> aSources,
                                                          const HolderTarget* apCreated = nullptr);
[[nodiscard]] bool FromHolderMenu(const Unavailable& aRefusal, const std::optional<HolderTarget>& aOpen);
[[nodiscard]] std::string_view BarterRefusal(Reason aReason);
[[nodiscard]] std::string_view HolderRefusal(Reason aReason);
[[nodiscard]] bool CanUseHolder(const Taker& aPlayer, const HolderRequest& aRequest);
[[nodiscard]] HolderEdit BindingEdit(const HolderMove& aMove, const std::optional<GiftOffer>& aOffer = {});
[[nodiscard]] bool MovableBinding(const Quantity& aStack);
[[nodiscard]] bool ValidBinding(const HolderBinding& aReceipt);
[[nodiscard]] bool CanMoveBinding(const HolderMove& aMove, const HolderRead& aHolder, const Bag& aBag);
[[nodiscard]] bool BindingFits(const HolderMove& aMove, std::span<const Quantity> aHolder,
                               std::span<const Quantity> aPlayer);
[[nodiscard]] std::optional<Amount> MovedBinding(const HolderEdit& aEdit, uint32_t aHandle, const HolderRead& aAfter);

struct HolderCredit
{
    bool announce{};
    bool shareKey{};
};
[[nodiscard]] HolderCredit CreditHolderTake(const Amount& aAmount, const std::optional<HolderTarget>& aSource,
                                            PlayerId aOther, bool aKey, bool aCredited);

enum class TransferStep : uint8_t
{
    Change,
    Wait,
    Partial,
    Done,
    Refuse
};
struct HolderTransfer
{
    HolderEdit edit;
    StackKey carried;
    TransferStep step{TransferStep::Change};
    int32_t moved{};
    int32_t giftValue{};
    uint32_t writes{};
};
[[nodiscard]] std::optional<HolderTransfer> PlanHolderMove(PlayerId aSender, PlayerId aHost, const HolderMove& aMove,
                                                           const HolderRead& aHolder, const Bag& aBag,
                                                           const std::optional<GiftOffer>& aOffer);
[[nodiscard]] HolderTransfer AdvanceTransfer(HolderTransfer aTransfer, const HolderRead& aBefore,
                                             const std::optional<HolderRead>& aAfter);
enum class HolderBlock : uint8_t
{
    Reader,
    Missing,
    Replaced
};
[[nodiscard]] bool RetryHolder(HolderBlock aReason, uint64_t aElapsed);
// Only these two orders have disjoint participants, chests and payments.
[[nodiscard]] bool IndependentChest(const ScriptAction& aBlocked, PlayerId aSender, const HolderRequest& aNext);
// Pin the original quantities. A reader wait can introduce new stock or a different personal stack.
[[nodiscard]] std::vector<Amount> PlanScriptStacks(const ScriptAction& aMove, const Bag& aPlayer, const Bag& aOther);
[[nodiscard]] bool CanMoveScriptStack(ScriptOp aOperation, const Amount& aPart, const Bag& aPlayer, const Bag& aOther);
// Signed change to the player. Never award an unequip, a refusal or someone else's simultaneous edit.
[[nodiscard]] int32_t ObservedMove(const HolderEdit& aEdit, const HolderRead& aBefore, const HolderRead& aAfter);
[[nodiscard]] bool ValidContents(const HolderContents& aContents);
[[nodiscard]] bool AnswersList(uint64_t aOpening, const HolderOpened& aReply, ActionId aRevision);
[[nodiscard]] std::optional<HolderEdit> NextHolderEdit(const HolderRead& aLocal, const Bag& aWanted);
} // namespace Coop
