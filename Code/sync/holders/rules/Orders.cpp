#include <holders/rules/Barter.h>
#include <holders/rules/Orders.h>
#include <party/rules/Payment.h>

namespace Coop
{
bool HoldersSettled(const std::deque<HolderOrder>& aOrders, size_t aReturns)
{
    return !aReturns && std::ranges::none_of(aOrders, [](const HolderOrder& aOrder) {
        return aOrder.credited || !CancelMenuOrder(aOrder);
    });
}

HolderQueue NextHolder(size_t aOrders, size_t aReturns)
{
    if (aReturns)
        return HolderQueue::ReturnStock;
    return aOrders ? HolderQueue::Order : HolderQueue::None;
}

bool CancelMenuOrder(const HolderOrder& aOrder)
{
    return std::holds_alternative<HolderRequest>(aOrder.request);
}

bool RetireShop(const Storefront& aShop, ActorLife aLife)
{
    return aShop.customer == aLife || aShop.merchant.id == HolderId{aLife.actor, aLife.life};
}

std::optional<Unavailable> RejectPress(bool aPort, uint64_t aLast, const HolderRequest& aRequest)
{
    if (!aPort)
        return Unavailable{aRequest.holder.object, Reason::TransferFailed};
    if (aRequest.press <= aLast)
        return Unavailable{aRequest.holder.object, Reason::StaleOffer, aRequest.press};
    return {};
}

HolderRevision UpdateHolder(const HolderTarget& aPrevious, const HolderContents& aContents, const HolderRead& aRead)
{
    return {aPrevious.handle != aRead.handle, aContents.revision == ActionId{} || aContents.items != aRead.items};
}

HolderPlan BeginOrder(const Taker& aPlayer, const HolderRequest& aRequest, const std::optional<GiftOffer>& aOffer)
{
    if (!MatchesGift(aRequest, aOffer))
        return {HolderOrderStep::Stale};
    if (aOffer && !aRequest.move)
        return {HolderOrderStep::GiftClose};
    if (aRequest.barter)
        return {HolderOrderStep::Barter};
    const bool close = !aRequest.move && aRequest.actor == aPlayer.body;
    if (close && aRequest.holder == HolderId{})
        return {HolderOrderStep::Close, true};
    if (!CanUseHolder(aPlayer, aRequest))
        return {HolderOrderStep::Reject, close};
    return {aRequest.move ? HolderOrderStep::Move : HolderOrderStep::Open, close};
}

ListRead StartHolder(const HolderRequest& aRequest, const HolderTarget& aTarget)
{
    return !aRequest.move && aTarget.id.life == LifeId{} ? ListRead::Prepare : ListRead::Read;
}

bool BorrowsGift(const std::optional<GiftOffer>& aOffer, PlayerId aSender, PlayerId aHost)
{
    return aOffer && aSender == aHost;
}

ListRead CheckHolder(const HolderRequest& aRequest, const std::optional<HolderRead>& aRead, const Bag& aBag,
                     bool aGiftOpen)
{
    if (!aRead)
        return ListRead::Wait;
    if (!aRead->handle)
        return ListRead::Lost;
    if (!aRequest.move)
        return ListRead::Open;
    if (aGiftOpen)
        return ListRead::Gift;
    if (aRequest.move->stack.item.HasBinding())
        return CanMoveBinding(*aRequest.move, *aRead, aBag) ? ListRead::Binding : ListRead::Insufficient;
    return ListRead::Transfer;
}

TransferProgress NextList(TransferProgress aProgress, const HolderEdit& aEdit, const HolderRead& aSeen,
                          const std::optional<HolderRead>& aAfter, unsigned aWrites)
{
    aProgress.again = false;
    auto delta = aEdit.delta;
    if (aAfter)
    {
        const auto amount = ObservedMove(aEdit, aSeen, *aAfter);
        aProgress.remaining = 0;
        if (!amount)
            return aProgress;
        if (aEdit.giftFilter)
            aProgress.value = AddGiftValue(aProgress.value, aAfter->giftUnit, amount);
        aProgress.moved += amount;
        delta += amount;
        const auto it = aAfter->items.find(aEdit.item);
        aProgress.before = it == aAfter->items.end() ? 0 : it->second;
        if (delta < -aProgress.before || delta > INT32_MAX - aProgress.before)
            return aProgress;
        aProgress.delta = delta;
        aProgress.again = delta && aWrites < 32;
    }
    aProgress.remaining = delta < 0 ? -delta : delta;
    return aProgress;
}

TransferCredit HolderCreditStep(const TransferProgress& aProgress)
{
    if (!aProgress.moved)
        return aProgress.remaining ? TransferCredit::Wait : TransferCredit::Refuse;
    return aProgress.remaining ? TransferCredit::Partial : TransferCredit::Done;
}

bool CanDeposit(bool aPort, int32_t aCount)
{
    return aPort && aCount > 0;
}

std::optional<HolderEdit> PlanDeposit(const HolderRead& aBefore, StackKey aItem, int32_t aCount)
{
    aItem.worn = aItem.wornLeft = false;
    const auto it = aBefore.items.find(aItem);
    const auto held = it == aBefore.items.end() ? 0 : it->second;
    if (!aBefore.handle || held < 0 || held > INT32_MAX - aCount)
        return {};
    return HolderEdit{std::move(aItem), held, aCount};
}

FeeStep StartFee(size_t aReturns, bool aPort, const ActorRole* apRole, const Tuition& aPayment)
{
    if (aReturns)
        return FeeStep::Wait;
    if (!aPort || !apRole || apRole->player || apRole->body != aPayment.trainer)
        return FeeStep::Finish;
    return FeeStep::Read;
}

namespace
{
FeePlan MissingFee(TrainerDeposit aFee)
{
    if (++aFee.missing < kProviderAttempts)
        return {FeeStep::Wait, aFee};
    return {FeeStep::Exhausted};
}
} // namespace

FeePlan PlanFee(const Tuition& aPayment, TrainerDeposit aFee, const std::optional<HolderTarget>& aTrainer,
                const std::optional<HolderRead>& aRead)
{
    if (!aTrainer)
        return MissingFee(aFee);
    if (!aRead)
        return {FeeStep::Wait, aFee};
    if (aRead->handle != aTrainer->handle)
        return MissingFee(aFee);
    const auto held = aRead->items.find(aPayment.gold);
    const auto count = held == aRead->items.end() ? 0 : held->second;
    const auto left = aPayment.paid - aFee.submitted;
    if (count > INT32_MAX - left)
        return {FeeStep::Finish};
    return {FeeStep::Pay, aFee, HolderEdit{aPayment.gold, count, left}};
}

FeePlan FinishFee(const Tuition& aPayment, TrainerDeposit aFee, uint32_t aHandle,
                  const std::optional<HolderRead>& aAfter)
{
    if (!aAfter)
        return {FeeStep::Wait, aFee};
    if (aAfter->handle != aHandle)
        return aAfter->attempted ? FeePlan{FeeStep::Finish} : MissingFee(aFee);
    // An immediate script spend is not permission to credit the same gold again.
    if (aAfter->attempted <= 0 || aAfter->attempted >= aPayment.paid - aFee.submitted)
        return {.step = FeeStep::Finish, .refresh = true};
    aFee.submitted += aAfter->attempted;
    return {.step = FeeStep::Wait, .next = aFee, .refresh = true};
}

RefreshStep HolderRefresh(bool aRoll, bool aRest, bool aViewers, bool aRefresh, bool aChanged)
{
    if ((aRoll || aRest || aViewers) && (aRefresh || aChanged))
        return aRoll ? RefreshStep::Prepare : RefreshStep::Inspect;
    return RefreshStep::Publish;
}

ListAudience HolderAudience(bool aRoll, bool aRest, bool aChanged, HolderId aId)
{
    if (aRoll || aRest)
        return ListAudience::All;
    return aChanged && aId.life != LifeId{} ? ListAudience::Body : ListAudience::Viewers;
}

MenuReply ReplyToViewer(PlayerId aHost, PlayerId aPlayer, const OpenHolder& aMenu, ListAudience aAudience,
                        bool aChanged)
{
    if (aPlayer == aHost)
        return {};
    return {aAudience == ListAudience::Viewers && (aChanged || aMenu.opening || aMenu.resend), aMenu.opening != 0};
}

HolderOrder QueueScript(PlayerId aHost, const ScriptAction& aMove, std::optional<Operation> aCharge)
{
    if (aCharge)
    {
        const auto owner = *aCharge == Operation::WorldScript ? aHost : aMove.player;
        return {owner, ScriptDebit{aMove.player, *aCharge, aMove.item, aMove.count, aMove.watch,
                                   aMove.operation == ScriptOp::Price}};
    }
    if (aMove.operation == ScriptOp::Gift || aMove.operation == ScriptOp::Dress)
        return {aHost, ScriptMove{aMove}};
    return {aMove.player, ScriptMove{aMove}};
}

ScriptWait WaitForHolder(const ScriptMove& aMove, HolderBlock aReason, uint64_t aNow, const HolderOrder* apNext)
{
    const bool close = !aMove.waitingSince && aReason == HolderBlock::Reader;
    if (!RetryHolder(aReason, aNow - aMove.waitingSince.value_or(aNow)))
        return {close, true, aReason != HolderBlock::Replaced};
    if (aReason == HolderBlock::Missing && apNext)
    {
        const auto* menu = std::get_if<HolderRequest>(&apNext->request);
        if (menu && IndependentChest(aMove.action, apNext->sender, *menu))
            return {.advance = true};
    }
    return {close};
}

ScriptTransferPlan BeginScriptMove(const ScriptMove& aMove, const Taker& aPlayer, const ActorRole* apRole,
                                   std::span<const ActorSource> aSources, bool aOther, bool aPort)
{
    const auto& action = aMove.action;
    if (action.operation == ScriptOp::Gift || action.operation == ScriptOp::Dress)
    {
        Gift gift{action.item, static_cast<int32_t>(action.count)};
        gift.dress = action.operation == ScriptOp::Dress;
        return {ScriptRoute::Gift, gift};
    }
    if (aPlayer.body.actor != action.character.actor)
        return {ScriptRoute::Stop};
    const auto other = action.target;
    if (apRole && apRole->player)
    {
        if (!aOther || apRole->body != other || apRole->owner == action.player)
            return {ScriptRoute::Stop};
        return {.route = ScriptRoute::Players, .other = apRole->owner};
    }
    if (action.operation == ScriptOp::Add)
        return {ScriptRoute::Add};
    const auto target = HostTarget({other.actor, other.life}, apRole, aSources);
    if (!target || !aPort)
        return {ScriptRoute::Stop};
    return {.route = ScriptRoute::Holder, .target = target, .prepare = other.life == LifeId{} && !aMove.handle};
}

std::optional<HolderBlock> CheckScriptRead(const ScriptMove& aMove, bool aPrepare,
                                           const std::optional<HolderRead>& aRead)
{
    if (!aRead)
        return HolderBlock::Reader;
    if (aPrepare && !aRead->handle)
        return HolderBlock::Missing;
    if (!aRead->handle || (aMove.handle && aRead->handle != aMove.handle))
        return HolderBlock::Replaced;
    return {};
}

bool AffectsShop(const Storefront& aShop, HolderId aId)
{
    return aShop.merchant.id == aId || aShop.chest.id == aId;
}

ScriptCredit CreditScript(const ScriptMove& aMove, int32_t aMoved)
{
    const auto left = aMove.parts[aMove.next].delta - aMoved;
    const auto next = aMove.next + (left ? 0u : 1u);
    return {left, next, next < aMove.parts.size()};
}
} // namespace Coop
