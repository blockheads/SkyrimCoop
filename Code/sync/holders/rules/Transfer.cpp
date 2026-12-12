#include <holders/rules/Transfer.h>
#include <party/rules/Ownership.h>
#include <party/rules/Payment.h>

namespace Coop
{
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

bool ValidReason(HolderReason aReason)
{
    return aReason == HolderReason::Remove || aReason == HolderReason::Steal || aReason == HolderReason::Container ||
           aReason == HolderReason::Teammate;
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

std::optional<BoundTake> MatchBoundTake(const HolderRequest& aRequest, const HolderRead& aHolder)
{
    // The alias mover resolves a placed source and moves one entire list to the player.
    // It cannot stamp a theft or recreate a binding in another container.
    const auto source = aRequest.holder.object;
    if (!aHolder.handle || source == SubjectId{} || source >= SubjectId{0xff000000} || !aRequest.move ||
        aRequest.move->action.store || aRequest.move->action.reason == HolderReason::Steal ||
        !ValidReason(aRequest.move->action.reason))
        return {};
    const auto& stack = aRequest.move->stack;
    const auto& item = stack.item;
    if (!item.WellFormed() || item.alias == SubjectId{} || item.worn || item.wornLeft || item.cannotWear ||
        stack.count <= 0)
        return {};
    const auto actual = std::ranges::find(aHolder.bindings, stack);
    if (actual == aHolder.bindings.end())
        return {};
    return BoundTake{aRequest.actor, source, actual->item};
}

bool FoundHolderKey(const Amount& aAmount, bool aKey, bool aCredited)
{
    // A reader can split one press across frames. Discover the key on the first actual take.
    if (aCredited || aAmount.delta <= 0 || !aKey)
        return false;
    const GrantFacts facts{
        .item = aAmount.item, .key = aKey, .operation = GrantOperation::Transfer, .source = GrantSource::Holder};
    return ClassifyGrant(facts) == Grant::MissingKey;
}

std::optional<HolderTransfer> PlanHolderMove(PlayerId aSender, PlayerId aHost, const HolderMove& aMove,
                                             const HolderRead& aHolder, const Bag& aBag)
{
    const auto& [item, count] = aMove.stack;
    const bool store = aMove.action.store;
    if (!aHolder.handle || count <= 0 || !Movable(item, !store && aHolder.process) ||
        !ValidReason(aMove.action.reason) || (aMove.action.gift && !IsGift(aMove.action)))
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
    return HolderTransfer{{std::move(source), held, store ? n : -n, player}, std::move(carried)};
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
    return aContents.revision != ActionId{} && aContents.holder.object != SubjectId{} &&
           std::ranges::all_of(aContents.items,
                               [](const auto& aRow) { return Movable(aRow.first, true) && aRow.second > 0; });
}

std::optional<HolderEdit> NextHolderEdit(const HolderRead& aLocal, const Bag& aWanted)
{
    // The copy's outfit owns wearing. Match quantities without manufacturing worn lists.
    std::map<StackKey, int64_t> needed;
    for (const auto& [key, count] : aWanted)
        needed[Unworn(key)] += count;
    for (const auto& [key, count] : aLocal.items)
        needed[Unworn(key)] -= count;
    for (const auto& [key, count] : aLocal.items)
    {
        const auto remove = -needed.at(Unworn(key));
        if (remove > 0 && Movable(key, aLocal.process))
            return HolderEdit{key, count, -static_cast<int32_t>(std::min<int64_t>(count, remove))};
    }
    for (const auto& [key, count] : needed)
        if (count > 0 && count <= INT32_MAX - Count(aLocal.items, key))
            return HolderEdit{key, Count(aLocal.items, key), static_cast<int32_t>(count)};
    return {};
}
} // namespace Coop
