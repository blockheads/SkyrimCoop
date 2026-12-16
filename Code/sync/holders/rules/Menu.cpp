#include <holders/rules/Barter.h>
#include <holders/rules/Menu.h>

namespace Coop
{
HolderStack ClassifyHolderStack(const StackKey& aItem)
{
    if (aItem.cannotWear)
        return HolderStack::Ignore;
    return aItem.HasBinding() ? HolderStack::Binding : HolderStack::Ordinary;
}

bool AllowHolderWrite(const HolderTarget& aTarget, const StackKey& aItem, int32_t aDelta, bool aPlayer)
{
    if (!aDelta || aDelta == INT32_MIN || !aItem.WellFormed() || aItem.cannotWear)
        return false;
    if (aItem.HasBinding())
        return aPlayer && !aItem.worn && !aItem.wornLeft;
    return !aPlayer || !aTarget.copy;
}

bool CanShowProvider(bool aDead, bool aDisabled)
{
    return !aDead && !aDisabled;
}

SelectionStep SelectTransfer(const SelectionFacts& aSeen)
{
    if (aSeen.fromPlayer == aSeen.toPlayer || aSeen.moving || aSeen.dropping || aSeen.reason == HolderReason::Sale)
        return SelectionStep::Native;
    const bool gift = aSeen.reason == HolderReason::Container && aSeen.actor && aSeen.giftOpen;
    if (gift ? aSeen.nativeWaiting : (!aSeen.playing || !aSeen.containerOpen || !aSeen.menu))
        return SelectionStep::Native;
    // Allocating a reference handle is a native side effect. Request one only for an eligible selection.
    if (!aSeen.handle)
        return SelectionStep::ReadHandle;
    if (!*aSeen.handle || *aSeen.handle != (gift ? aSeen.provider : aSeen.menu))
        return SelectionStep::Native;
    if (!gift)
        return SelectionStep::Post;
    return aSeen.playing ? SelectionStep::Gift : SelectionStep::Consume;
}

LootAction LootRoll(LootWorld aWorld, LootOwner aOwner, LootStep aStep, bool aPlaying)
{
    if (!AllowLoot(aWorld, aOwner, aStep))
        return LootAction::Suppress;
    return aStep == LootStep::Leveled || aOwner == LootOwner::Player || !aPlaying ? LootAction::Native
                                                                                  : LootAction::Observe;
}

SelectionStep SelectTrade(bool aPlaying, bool aControl)
{
    if (!aPlaying)
        return SelectionStep::Native;
    return aControl ? SelectionStep::Post : SelectionStep::Consume;
}

MenuChange ChangeMenu(const std::optional<HolderTarget>& aOpen, const std::optional<HolderTarget>& aTarget, bool aList,
                      bool aBarter)
{
    return {aOpen && aOpen->id.life == LifeId{}, aOpen || aTarget, aTarget && aBarter, aTarget && aList && !aBarter};
}

bool GiftList(uint64_t aTicket, const std::optional<GiftWindow>& aWindow)
{
    return aTicket && aWindow && aWindow->offer.ticket == aTicket;
}

bool NewHolderLife(ActorLife aLocal, ActorLife aLife)
{
    return aLocal != aLife;
}

bool LostSelection(const std::optional<HolderMove>& aMove, bool aUnreadable)
{
    return aMove || aUnreadable;
}

HolderRemoval RetireHolder(HolderId aId, const std::optional<HolderTarget>& aOpen)
{
    return {false, aId, aOpen && aOpen->id == aId};
}

HolderRemoval ChestChange(const ObjectReport& aState, const CopyView& aView, const std::optional<HolderTarget>& aOpen)
{
    if (aState.id.birth == ActionId{})
        return {};
    const bool gone = (aState.fields & ObjectFlags) && aState.state.flags.deleted;
    HolderRemoval result;
    if (gone)
        result = RetireHolder({SubjectId{aState.id.form}, {}, aState.id.birth}, aOpen);
    result.refresh = aView.here == aView.host && (gone || (!aState.snap && (aState.fields & ObjectCreate)));
    return result;
}

bool AcceptList(ActionId aCurrent, ActionId aReceived)
{
    // A reopened menu may need the same revision again.
    return aReceived >= aCurrent;
}

bool ListedHolder(bool aList, const std::optional<HolderTarget>& aOpen, HolderId aId)
{
    return aList && aOpen && aOpen->id == aId;
}

MenuPlan PlanMenu(HolderMenu aMenu, bool aUnreadable, const std::optional<HolderMove>& aMove, bool aBarter,
                  std::optional<HolderTarget> aTarget, const std::optional<HolderTarget>& aOpen, uint64_t aOpening,
                  ActionId aRevision)
{
    if (aUnreadable)
        return {HolderMenuStep::Refuse};
    if (aTarget && !aMenu.actor && aMenu.form >= 0xff000000 &&
        (aTarget->form != aMenu.form || aTarget->handle != aMenu.handle))
        aTarget.reset();
    if (!aMove)
        return {aTarget ? HolderMenuStep::Read : HolderMenuStep::Open, aTarget};
    if (aTarget && !aBarter && IsGift(aMove->action))
        return {HolderMenuStep::Gift, aTarget};
    if (!aTarget || !SameMenu(*aTarget, aOpen) || aBarter != (aOpening != 0))
        return {HolderMenuStep::Gone};
    if (aBarter && aRevision == ActionId{})
        return {HolderMenuStep::Stale};
    return {aBarter ? HolderMenuStep::Barter : HolderMenuStep::Submit, aTarget};
}

MenuPlan ResolveOpening(const HolderTarget& aTarget, const std::optional<HolderRead>& aRead)
{
    if (!aRead)
        return {HolderMenuStep::Wait};
    if (aRead->handle != aTarget.handle)
        return {HolderMenuStep::Open};
    return {HolderMenuStep::Open, aTarget};
}

bool VisibleHolder(HolderId aId, const std::optional<HolderTarget>& aChest, const std::optional<HolderTarget>& aOpen,
                   const CopyView& aView)
{
    return (aChest && aChest->id == aId) || ShowContents(aId, aOpen, aView);
}

bool ForgetHolder(HolderId aId, const std::optional<HolderTarget>& aChest, const std::optional<HolderTarget>& aOpen,
                  const CopyView& aView, bool aDirty)
{
    return !VisibleHolder(aId, aChest, aOpen, aView) ||
           (!aDirty && (aId.life != LifeId{} || aId.birth != ActionId{}) && (!aOpen || aOpen->id != aId));
}

ReplicaStep PlanReplica(HolderId aId, const std::optional<HolderTarget>& aTarget, bool aDirty,
                        const std::optional<ActorKey>& aBinding, bool aChanged,
                        const std::optional<HolderTarget>& aOpen, bool aList, uint64_t aPending)
{
    if (aTarget && !aDirty && aBinding == aTarget->copy && !aChanged)
        return ReplicaStep::Skip;
    const bool listed = ListedHolder(aList, aOpen, aId);
    if (listed && aPending)
        return ReplicaStep::Skip;
    if (!aTarget)
        return listed ? ReplicaStep::Pending : ReplicaStep::Skip;
    return listed ? ReplicaStep::Listed : ReplicaStep::Reconcile;
}

bool PrepareReplica(HolderId aId)
{
    return aId.birth != ActionId{};
}

ReconcileStep BeginReconcile(const std::optional<HolderRead>& aRead, HolderTarget aTarget, bool aListed,
                             const std::optional<HolderTarget>& aOpen)
{
    if (!aRead)
        return ReconcileStep::Retry;
    aTarget.handle = aRead->handle;
    if (!aTarget.handle || (aListed && !SameMenu(aTarget, aOpen)))
        return aListed ? ReconcileStep::Refuse : ReconcileStep::Stop;
    return ReconcileStep::Edit;
}

ReconcileStep ContinueReconcile(const std::optional<HolderEdit>& aEdit, bool aListed,
                                const std::optional<HolderEdit>& aSubmitted, unsigned aEdits)
{
    if (!aEdit || (aListed && aEdit == aSubmitted))
        return aListed ? ReconcileStep::Check : ReconcileStep::Stop;
    return aEdits >= 32 ? ReconcileStep::Retry : ReconcileStep::Edit;
}

ReconcileResult ResolveReconcile(const HolderEdit& aEdit, bool aListed, const HolderRead& aBefore,
                                 const std::optional<HolderRead>& aAfter)
{
    if (!aAfter)
        return {ReconcileStep::Retry};
    if (aAfter->handle != aBefore.handle)
        return {aListed ? ReconcileStep::Refuse : ReconcileStep::Stop};
    if (ObservedMove(aEdit, aBefore, *aAfter))
        return {ReconcileStep::Edit};
    // An attempted call with no visible effect may still arrive.
    return {aListed ? ReconcileStep::Check : ReconcileStep::Stop, aListed && aAfter->attempted,
            !aAfter->attempted && aAfter->items != aBefore.items};
}

LootCheck CheckLoot(HolderId aId, const HolderRead& aSeen, const Bag& aWanted, unsigned aAttempts)
{
    auto mismatch = FirstLootMismatch(aSeen.items, aWanted);
    if (!mismatch)
        return {.ready = true};
    constexpr unsigned kChecks = 8;
    const bool reported = aAttempts == kChecks;
    if (!reported && ++aAttempts < kChecks)
        return {aAttempts, true};
    mismatch->canSubmit = CanSubmitUnmatched(aId, aSeen.dead);
    return {aAttempts, false, mismatch->canSubmit, reported ? std::nullopt : std::move(mismatch)};
}

bool TryBinding(bool aPlaying, bool aEarlier)
{
    return aPlaying && !aEarlier;
}

std::optional<ItemId> BoundResult(const HolderMove& aMove, const std::optional<HolderRead>& aAfter)
{
    if (!aAfter)
        return {};
    return aMove.stack.item.base;
}

MenuFinish FinishMenu(size_t aQueued)
{
    // A batch can report each refusal once, with the barter response first.
    return {!aQueued, {MenuNotice::Barter, MenuNotice::Holder}};
}

TradeReply ResolveTrade(const BarterResult& aResult, uint64_t aOpening, std::optional<float> aAward)
{
    if (aResult.refusal && (aAward || aResult.press == aOpening))
        return {aResult.refusal};
    if (aAward && *aAward > 0)
        return {{}, aAward};
    return {};
}

ShopStep ReceiveShop(const ShopView& aShop, uint64_t aOpening, const std::optional<HolderTarget>& aOpen,
                     ActionId aRevision, const CopyView& aView)
{
    const auto& stock = aShop.stock;
    if (!aOpening || aShop.opening != aOpening || !aOpen || stock.revision < aRevision)
        return ShopStep::Ignore;
    if (!ValidShop(stock) || stock.merchant != aOpen->id)
        return ShopStep::Close;
    if (aView.here == aView.host)
        return ShopStep::Revise;
    const auto merchant = LocalTarget(stock.merchant, aView);
    return merchant && merchant->copy == aOpen->copy ? ShopStep::Show : ShopStep::Revise;
}
} // namespace Coop
