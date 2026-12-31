#include <holders/rules/Transfer.h>
#include <party/rules/Ownership.h>
#include <party/rules/Payment.h>

namespace Coop
{
bool AllowLoot(LootWorld aWorld, LootOwner aOwner, LootStep aStep)
{
    // 16129 also supplies an actor's fixed outfit. Only its random entries go through 16128.
    if (aStep == LootStep::Initialize && aOwner != LootOwner::Container)
        return true;
    if (aOwner == LootOwner::Copy)
        return false;
    return aOwner == LootOwner::Player || aWorld != LootWorld::Guest;
}

bool PublishRoll(LootWorld aWorld, LootOwner aOwner, LootStep aStep)
{
    return aWorld == LootWorld::Home && aOwner == LootOwner::Container && aStep == LootStep::Initialize;
}

bool RetryHolder(HolderBlock aReason, uint64_t aElapsed)
{
    // A missing initial reference can only be transient. Reader stalls may span loading screens.
    if (aReason == HolderBlock::Missing)
        return aElapsed < 2000;
    return aReason == HolderBlock::Reader && aElapsed < 30000;
}

bool IndependentChest(const ScriptAction& aBlocked, PlayerId aSender, const HolderRequest& aNext)
{
    return aBlocked.target.life == LifeId{} && aBlocked.player != aSender && !aNext.barter &&
           aNext.holder.life == LifeId{} && aNext.holder.object != SubjectId{} &&
           aNext.holder.object != aBlocked.target.actor;
}

namespace
{
std::optional<uint32_t> GiftFilter(const std::optional<GiftOffer>& aOffer)
{
    return aOffer ? std::optional{aOffer->filter} : std::nullopt;
}

int32_t Count(const Bag& aBag, const StackKey& aItem)
{
    const auto row = aBag.find(aItem);
    return row == aBag.end() ? 0 : row->second;
}

StackKey Unworn(StackKey aItem)
{
    aItem.worn = aItem.wornLeft = false;
    return aItem;
}

int64_t Carried(const Bag& aBag, const StackKey& aItem)
{
    int64_t count = 0;
    for (const auto& [key, n] : aBag)
        if (key.base == aItem.base && Unworn(key) == aItem)
            count += n;
    return count;
}

// A copy's outfit owns wearing. Match quantities without manufacturing worn lists.
std::map<StackKey, int64_t> MissingLoot(const Bag& aLocal, const Bag& aWanted)
{
    std::map<StackKey, int64_t> needed;
    // Neither list can add or remove an alias. Only a holder receipt moves the original.
    for (const auto& [key, count] : aWanted)
        if (!key.HasBinding())
            needed[Unworn(key)] += count;
    for (const auto& [key, count] : aLocal)
        if (!key.HasBinding())
            needed[Unworn(key)] -= count;
    return needed;
}

bool ValidMenuAction(HolderAction aAction)
{
    if (aAction.gift)
        return IsGift(aAction);
    if (aAction.reason == HolderReason::Steal)
        return !aAction.store;
    return aAction.reason == HolderReason::Remove || aAction.reason == HolderReason::Container ||
           aAction.reason == HolderReason::Teammate;
}

bool ValidHolder(HolderId aId)
{
    if (aId.object == SubjectId{} || aId.object == SubjectId{kPlayerRef})
        return false;
    if (aId.life != LifeId{})
        return aId.birth == ActionId{};
    return aId.object <= SubjectId{UINT32_MAX} && (aId.object >= SubjectId{0xff000000}) == (aId.birth != ActionId{});
}

bool Movable(const StackKey& aItem, bool aProcess)
{
    return aItem.WellFormed() && !aItem.HasBinding() && !aItem.cannotWear &&
           (aProcess || (!aItem.worn && !aItem.wornLeft));
}
} // namespace

bool CanUseHolder(const Taker& aPlayer, const HolderRequest& aRequest)
{
    return aPlayer.body == aRequest.actor && aPlayer.alive && !aPlayer.controlsLocked && aRequest.press;
}

HolderEdit BindingEdit(const HolderMove& aMove, const std::optional<GiftOffer>& aOffer)
{
    const auto count = aMove.stack.count;
    const bool store = aMove.action.store;
    return {aMove.stack.item, store ? 0 : count, store ? count : -count, aMove.action, &BindingFits, GiftFilter(aOffer)};
}

bool MovableBinding(const Quantity& aStack)
{
    const auto& item = aStack.item;
    return item.alias != SubjectId{} && item.base != kGold && item.base < ItemId{0xff000000} && item.WellFormed() &&
           !item.worn && !item.wornLeft && !item.cannotWear && aStack.count > 0 && aStack.count <= INT16_MAX;
}

bool ValidBinding(const HolderBinding& aReceipt)
{
    const auto& [id, move] = aReceipt;
    if (!ValidHolder(id) || !MovableBinding(move.stack))
        return false;
    if (move.action.reason == HolderReason::Sale)
        return !move.action.gift && !move.stack.item.quest && id.birth == ActionId{};
    return ValidMenuAction(move.action) && (!move.action.gift || id.life != LifeId{});
}

bool BindingFits(const HolderMove& aMove, std::span<const Quantity> aHolder, std::span<const Quantity> aPlayer)
{
    const auto from = aMove.action.store ? aPlayer : aHolder;
    const auto to = aMove.action.store ? aHolder : aPlayer;
    const auto same = [&](const Quantity& aRow) { return aRow.item.alias == aMove.stack.item.alias; };
    return MovableBinding(aMove.stack) && std::ranges::count_if(from, same) == 1 &&
           std::ranges::find(from, aMove.stack) != from.end() && std::ranges::none_of(to, same);
}

bool CanMoveBinding(const HolderMove& aMove, const HolderRead& aHolder, const Bag& aBag)
{
    if (!aHolder.handle || !ValidMenuAction(aMove.action))
        return false;
    std::vector<Quantity> player;
    for (const auto& [item, count] : aBag)
        if (item.alias == aMove.stack.item.alias && count > 0)
            player.push_back({item, count});
    return BindingFits(aMove, aHolder.bindings, player);
}

std::optional<Amount> MovedBinding(const HolderEdit& aEdit, uint32_t aHandle, const HolderRead& aAfter)
{
    if (!aHandle || aHandle != aAfter.handle || !aEdit.player || aAfter.attempted <= 0 ||
        (aEdit.player->store ? aAfter.attempted : -aAfter.attempted) != aEdit.delta)
        return {};
    // 16059 can stamp the thief's list with its former owner. Read the actual destination.
    const bool store = aEdit.player->store;
    const auto& dest = store ? aAfter.bindings : aAfter.playerBindings;
    for (const auto& stack : dest)
    {
        if (stack.item.alias != aEdit.item.alias || stack.item.base != aEdit.item.base || stack.count != aAfter.attempted)
            continue;
        const HolderMove reverse{{!store}, stack};
        if (BindingFits(reverse, aAfter.bindings, aAfter.playerBindings))
            return Amount{store ? aEdit.item : stack.item, -aEdit.delta};
    }
    return {};
}

HolderCredit CreditHolderTake(const Amount& aAmount, const std::optional<HolderTarget>& aSource, PlayerId aOther,
                              bool aKey, bool aCredited)
{
    // Skyrim can split one press across frames. Only the first actual take is a find.
    if (aCredited || aAmount.delta <= 0)
        return {};
    const auto grant = ClassifyGrant(
        {.item = aAmount.item, .key = aKey, .operation = GrantOperation::Transfer, .source = GrantSource::Holder});
    const bool key = grant == Grant::MissingKey;
    const bool binding = aSource && grant == Grant::Shared;
    // An exchange between two players stays inside the party.
    return {.announce = aOther == PlayerId{} && (key || binding), .shareKey = key};
}

std::optional<HolderTransfer> PlanHolderMove(PlayerId aSender, PlayerId aHost, const HolderMove& aMove,
                                             const HolderRead& aHolder, const Bag& aBag,
                                             const std::optional<GiftOffer>& aOffer)
{
    const auto& [item, count] = aMove.stack;
    const bool store = aMove.action.store;
    if (!aHolder.handle || count <= 0 || !Movable(item, !store && aHolder.process) ||
        !ValidMenuAction(aMove.action))
        return {};

    auto carried = Unworn(item);
    // The guest's copy can have already unequipped the same piece. Only wearing belongs to the
    // holder. Find the host's actual list key and keep every item property in the comparison.
    auto source = item;
    if (!store && aHolder.process && !Count(aHolder.items, item))
        for (const auto& [key, n] : aHolder.items)
            if (n > 0 && key.base == item.base && Unworn(key) == carried)
            {
                source = key;
                break;
            }

    // With no native target 16059 doesn't stamp the theft. Only a verified owner can supply the stamp.
    if (aMove.action == HolderActions::Steal && item.owner == ItemId{} && item.base != kGold)
        carried.owner = aHolder.owner;

    const int32_t held = Count(aHolder.items, source);
    const int32_t owned = Count(aBag, carried);
    const int32_t available = store ? owned : held;
    const int32_t destination = store ? held : owned;
    if (available <= 0 || destination < 0 || destination == INT32_MAX)
        return {};
    const auto n = std::min({count, available, INT32_MAX - destination});
    const auto player = aSender == aHost ? std::optional{aMove.action} : std::nullopt;
    return HolderTransfer{{std::move(source), held, store ? n : -n, player, nullptr, GiftFilter(aOffer)},
                          std::move(carried)};
}

HolderTransfer AdvanceTransfer(HolderTransfer aTransfer, const HolderRead& aBefore,
                               const std::optional<HolderRead>& aAfter)
{
    constexpr uint32_t kMaxWrites = 32;
    if (!aAfter)
    {
        aTransfer.step = aTransfer.moved ? TransferStep::Partial : TransferStep::Wait;
        return aTransfer;
    }
    const auto amount = ObservedMove(aTransfer.edit, aBefore, *aAfter);
    if (!amount)
    {
        aTransfer.step = aTransfer.moved ? TransferStep::Done : TransferStep::Refuse;
        return aTransfer;
    }
    if (aTransfer.edit.giftFilter)
        aTransfer.giftValue = AddGiftValue(aTransfer.giftValue, aAfter->giftUnit, amount);
    aTransfer.moved += amount;
    aTransfer.edit.delta += amount;
    aTransfer.edit.before = Count(aAfter->items, aTransfer.edit.item);
    ++aTransfer.writes;
    const auto nextCount = int64_t{aTransfer.edit.before} + aTransfer.edit.delta;
    if (!aTransfer.edit.delta || aTransfer.edit.before < 0 || nextCount < 0 || nextCount > INT32_MAX)
    {
        aTransfer.step = TransferStep::Done;
        return aTransfer;
    }
    aTransfer.step = aTransfer.writes >= kMaxWrites ? TransferStep::Partial : TransferStep::Change;
    return aTransfer;
}

std::vector<Amount> PlanScriptStacks(const ScriptAction& aMove, const Bag& aPlayer, const Bag& aOther)
{
    if (!aMove.count || aMove.count > INT32_MAX || aMove.item == ItemId{} || aMove.item >= ItemId{0xff000000})
        return {};
    const auto count = static_cast<int32_t>(aMove.count);
    if (aMove.operation == ScriptOp::Add)
        return {{StackKey{aMove.item}, count}};
    if (aMove.operation == ScriptOp::Store)
        return StackDebits(aPlayer, aMove.item, count);
    if (aMove.operation != ScriptOp::Take)
        return {};
    auto parts = StackDebits(aOther, aMove.item, count);
    for (auto& part : parts)
        part.delta = -part.delta;
    return parts;
}

bool CanMoveScriptStack(ScriptOp aOperation, const Amount& aPart, const Bag& aPlayer, const Bag& aOther)
{
    if (!aPart.item.WellFormed() || aPart.item.RequiresActorState() || !aPart.delta || aPart.delta == INT32_MIN)
        return false;
    const bool store = aOperation == ScriptOp::Store;
    const auto count = store ? -aPart.delta : aPart.delta;
    const auto held = Count(store ? aOther : aPlayer, aPart.item);
    if (count <= 0 || held < 0 || held > INT32_MAX - count)
        return false;
    if (aOperation == ScriptOp::Add)
        return aPart.item == StackKey{aPart.item.base};
    return (store || aOperation == ScriptOp::Take) && Count(store ? aPlayer : aOther, aPart.item) >= count;
}

int32_t ObservedMove(const HolderEdit& aEdit, const HolderRead& aBefore, const HolderRead& aAfter)
{
    if (!aBefore.handle || aBefore.handle != aAfter.handle || aEdit.delta == INT32_MIN || aAfter.attempted <= 0)
        return 0;
    // A worn list can change key even if 16059 did not remove it.
    const auto item = Unworn(aEdit.item);
    const auto taken = Carried(aBefore.items, item) - Carried(aAfter.items, item);
    const auto limit = std::clamp(-aEdit.delta, -aAfter.attempted, aAfter.attempted);
    return static_cast<int32_t>(std::clamp<int64_t>(taken, std::min(0, limit), std::max(0, limit)));
}

bool ValidContents(const HolderContents& aContents)
{
    return aContents.revision != ActionId{} && ValidHolder(aContents.holder) &&
           std::ranges::all_of(aContents.items,
                               [](const auto& aRow) { return Movable(aRow.first, true) && aRow.second > 0; });
}

bool AnswersList(uint64_t aOpening, const HolderOpened& aReply, ActionId aRevision)
{
    return aOpening && aReply.opening == aOpening && aReply.revision != ActionId{} && aRevision >= aReply.revision;
}

bool CanSubmitUnmatched(HolderId aHolder, bool aDead)
{
    // Only a living actor can roll a pickpocket attempt at 51141 before the host sees the move.
    return ValidHolder(aHolder) && (aHolder.life == LifeId{} || aDead);
}

std::optional<LootMismatch> FirstLootMismatch(const Bag& aLocal, const Bag& aWanted)
{
    // No possible edit can also mean a worn stack is still waiting for a process.
    for (const auto& [item, missing] : MissingLoot(aLocal, aWanted))
        if (missing)
            return LootMismatch{item, missing};
    return {};
}

std::optional<HolderEdit> NextHolderEdit(const HolderRead& aLocal, const Bag& aWanted)
{
    const auto needed = MissingLoot(aLocal.items, aWanted);
    for (const auto& [key, count] : aLocal.items)
    {
        if (!Movable(key, aLocal.process))
            continue;
        const auto remove = -needed.at(Unworn(key));
        if (remove > 0)
            return HolderEdit{key, count, -static_cast<int32_t>(std::min<int64_t>(count, remove))};
    }
    for (const auto& [key, count] : needed)
        if (count > 0 && count <= INT32_MAX - Count(aLocal.items, key))
            return HolderEdit{key, Count(aLocal.items, key), static_cast<int32_t>(count)};
    return {};
}
} // namespace Coop
