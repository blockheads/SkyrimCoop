#include <fake/FakeInventory.h>
#include <utility>
namespace Coop
{
std::optional<LooseItem> FakeInventory::InspectLoose(SubjectId aObject)
{
    ++inspections;
    const auto object = Observe(aObject);
    if (!object.stack || !object.inWorld)
        return {};
    return LooseItem{
        .object = aObject, .item = object.stack->item, .present = *object.inWorld, .count = object.stack->count};
}

BodyAccess FakeInventory::Place(const Pose& aPose, bool aHeld)
{
    ++placementAttempts;
    if (!objects.contains(aPose.object))
        return BodyAccess::Unloaded;
    if (!objects.at(aPose.object))
        return BodyAccess::Absent;
    if (held == aPose.object)
        return BodyAccess::Busy;
    if (aHeld)
        supported.insert(aPose.object);
    else
        Free(aPose.object);
    positions[aPose.object] = aPose;
    ++placements;
    return BodyAccess::Placed;
}

bool FakeInventory::TryGrab(SubjectId aObject)
{
    if (!grips || held || !objects[aObject])
        return false;
    ++nativePress;
    held = aObject;
    return true;
}

LocalObject FakeInventory::Observe(SubjectId aObject)
{
    if (!objects.contains(aObject))
        return {held, {}};
    LocalObject seen{held, objects.at(aObject)};
    if (stacks.contains(aObject))
        seen.stack = stacks.at(aObject);
    seen.leveled = leveled.contains(aObject);
    return seen;
}

void FakeInventory::MatchRoll(SubjectId aObject, ItemId aPrevious, ItemId aBase)
{
    const auto seen = Observe(aObject);
    if (seen.leveled && seen.held != aObject && seen.inWorld == true && seen.stack &&
        seen.stack->item.base == aPrevious)
        stacks.at(aObject).item.base = aBase;
}

void FakeInventory::ReleaseGrip(NativeGrip aGrip)
{
    if (Hand() != aGrip)
        return;
    ++releases;
    held.reset();
    if (reenter)
        reenter();
}

void FakeInventory::RemoveFromWorld(SubjectId aObject)
{
    ++deletes;
    ++removals;
    objects.at(aObject) = false;
    if (reenter)
        reenter();
}

std::optional<int32_t> FakeInventory::CountStack(const StackKey& aItem)
{
    if (reader)
        return {};
    return bag.contains(aItem) ? bag.at(aItem) : 0;
}

std::optional<Bag> FakeInventory::ReadStacks(ItemId aBase)
{
    if (reader)
        return {};
    Bag result;
    for (const auto& [key, count] : bag)
        if ((aBase == ItemId{} || key.base == aBase) && count)
            result.emplace(key, count);
    return result;
}

bool FakeInventory::PickUp(SubjectId aObject, const Quantity& aStack, int32_t aObserved)
{
    ++pickupAttempts;
    if (const auto callback = std::exchange(beforePickup, {}))
        callback();
    const auto seen = Observe(aObject);
    if (seen.held == aObject || seen.inWorld != true || seen.stack != aStack || CountStack(aStack.item) != aObserved)
        return false;
    if (refusePickup)
        return true; // The original ran. The reference and the bag stayed unchanged.
    // 40533 adds the whole list (16052), then deletes the reference. Calling it again would add twice.
    pickups.push_back(aStack);
    bag[aStack.item] += aStack.count;
    ++writes;
    objects.at(aObject) = false;
    ++removals;
    if (reenter)
        reenter();
    return true;
}

void FakeInventory::Adjust(const StackKey& aItem, int32_t aObserved, int32_t aDelta)
{
    if (reader || aItem.RequiresActorState() || !aItem.WellFormed() || !aDelta || aDelta == INT32_MIN ||
        CountStack(aItem) != aObserved)
        return;
    bag[aItem] += aDelta;
    ++adjustments;
    ++writes;
    if (reenter)
        reenter();
}

AliasObservation FakeInventory::Transfer(const AliasWork& aWork)
{
    operations.push_back(aWork);
    const auto& move = aWork.move;
    const auto id = move.list.stack;
    if (reader)
        return {move, AliasAccess::ReadersBusy};
    if (aWork.operation == AliasOperation::Move)
    {
        if (!refuse && holders.contains(id) && holders.at(id) == move.list.source)
        {
            if (const auto row = bound.find(id); row != bound.end())
            {
                const auto& stack = row->second;
                if (stack.alias != id || stack.base != move.list.item || stack.worn || stack.wornLeft)
                    return {move, AliasAccess::Cancelled};
                ++bag[stack];
            }
            holders.erase(id);
            holders.emplace(id, move.target.actor);
            ++aliasEvents;
        }
        if (reenter)
            reenter();
    }
    if (!holders.contains(id))
        return {move, AliasAccess::Observed, {}, {}};
    if (uncertain)
        return {move, AliasAccess::Observed, false, {}};
    return {move, AliasAccess::Observed, holders.at(id) == move.list.source, holders.at(id) == move.target.actor};
}
} // namespace Coop
