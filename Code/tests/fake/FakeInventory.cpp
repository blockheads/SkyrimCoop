#include <algorithm>
#include <core/ReferenceTypes.h>
#include <fake/FakeInventory.h>
#include <utility>

namespace Coop
{
std::optional<GroundStack> FakeInventory::InspectDrop(NativeDrop aRef)
{
    if (loose.contains(aRef))
        return loose.at(aRef);
    return {};
}

DropRead FakeInventory::PlaceDrop(const LooseItem& aItem, std::optional<NativeDrop> aOriginal)
{
    const Quantity stack{aItem.item, aItem.count};
    const auto& origin = *aItem.drop;
    if (origin.image)
    {
        const auto found =
            std::ranges::find_if(loose, [&](const auto& aRow) { return aRow.first.form == origin.image; });
        if (found == loose.end())
            return {DropState::Unloaded};
        aOriginal = found->first;
    }
    if (!aOriginal)
    {
        if (cannotMake)
            return {};
        if (!attached)
            return {DropState::Unloaded};
        const auto back = kept.find(stack.item.alias);
        if (stack.item.HasBinding())
        {
            if (reader)
                return {DropState::Unloaded};
            const auto actual = bag.find(stack.item);
            if (!sameDropSpace || actual == bag.end() || actual->second != stack.count)
                return {};
            bag.erase(actual);
            ++boundDrops;
        }
        else
            ++created;
        const auto n = static_cast<uint32_t>(created + boundDrops);
        const bool returned = stack.item.HasBinding() && back != kept.end();
        uint32_t form = 0xff003000 + n;
        if (!returned && !freeForms.empty())
        {
            form = freeForms.back();
            freeForms.pop_back();
        }
        const auto made = returned ? back->second : NativeDrop{form, 12 + n};
        loose[made] = {stack, origin.site};
        if (returned)
            dropNames.Return(made);
        if (!dropNames.Bind(made, aItem.object, false))
            return {};
        aOriginal = made;
    }
    else if (!loose.contains(*aOriginal) || loose.at(*aOriginal).stack != stack ||
             !dropNames.Bind(*aOriginal, aItem.object, !origin.image))
        return {};
    // A drop's own binding replaces the image's name for the same reference.
    std::erase_if(twins, [&](const auto& aRow) {
        if (aRow.second != *aOriginal || !imageNames.erase(aRow.first))
            return false;
        objects.erase(aRow.first);
        stacks.erase(aRow.first);
        return true;
    });
    twins[aItem.object] = *aOriginal;
    objects[aItem.object] = true;
    removed.erase(aItem.object);
    stacks[aItem.object] = stack;
    return {DropState::Bound, aOriginal->form};
}

size_t FakeInventory::NameImage()
{
    size_t named{};
    for (const auto& [ref, ground] : loose)
    {
        const auto name = ImageId(ref.form);
        if (name == SubjectId{} || std::ranges::any_of(twins, [&](const auto& aRow) { return aRow.second == ref; }) ||
            twins.contains(name))
            continue;
        twins[name] = ref;
        objects[name] = true;
        stacks[name] = ground.stack;
        imageNames.insert(name);
        (void)dropNames.NameImage(ref, name);
        ++named;
    }
    return named;
}

bool FakeInventory::ReleaseDrop(NativeDrop aRef, const Quantity* apWithdraw)
{
    if (apWithdraw && loose.contains(aRef) && loose.at(aRef).stack == *apWithdraw)
    {
        if (apWithdraw->item.HasBinding())
        {
            if (reader)
                return false;
            bag[apWithdraw->item] += apWithdraw->count;
            ++reclaimedDrops;
        }
        loose.erase(aRef);
    }
    dropNames.Release(aRef);
    ++releasedDrops;
    return true;
}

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
    bodyWrites.push_back({aPose, aHeld});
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
    LocalObject seen{held};
    seen.deleted = removed.contains(aObject);
    seen.removed = seen.deleted || disabled.contains(aObject);
    if (!objects.contains(aObject))
        return seen;
    seen.inWorld = objects.at(aObject);
    if (stacks.contains(aObject))
        seen.stack = stacks.at(aObject);
    seen.leveled = leveled.contains(aObject);
    seen.blocked = blocked.contains(aObject);
    return seen;
}

void FakeInventory::MatchRoll(SubjectId aObject, ItemId aPrevious, ItemId aBase)
{
    const auto seen = Observe(aObject);
    if (seen.leveled && seen.held != aObject && seen.inWorld == true && seen.stack &&
        seen.stack->item.base == aPrevious)
    {
        stacks.at(aObject).item.base = aBase;
        ++rolled;
    }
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

void FakeInventory::DeleteDrop(SubjectId aObject, bool aCollected)
{
    if (held == aObject)
        held.reset();
    supported.erase(aObject);
    if (const auto it = twins.find(aObject); it != twins.end())
    {
        loose.erase(it->second);
        if (aCollected)
            freeForms.push_back(it->second.form);
    }
    // Deleted or collected, never unloaded: the adapter tells them apart by the change record (35593).
    removed.insert(aObject);
    if (aCollected)
        objects.erase(aObject);
    else if (objects.contains(aObject))
        objects.at(aObject) = false;
}

void FakeInventory::RemoveFromWorld(SubjectId aObject)
{
    ++deletes;
    ++removals;
    if (twins.contains(aObject))
        loose.erase(twins.at(aObject));
    objects.at(aObject) = false;
    removed.insert(aObject);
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
    // A whole bag waits for every item menu, one base only for a menu that is not the watched shop.
    if (reader || menu == OpenBag::Other || (menu == OpenBag::Barter && aBase == ItemId{}))
        return {};
    Bag result;
    for (const auto& [key, count] : bag)
        if ((aBase == ItemId{} || key.base == aBase) && count &&
            (unreadable == SubjectId{} || key.alias != unreadable))
            result.emplace(key, count);
    return result;
}

bool FakeInventory::PickUp(SubjectId aObject, const Quantity& aStack, int32_t aObserved, bool aBought)
{
    if (!CanCollect(menu, aBought))
        return false;
    ++pickupAttempts;
    if (const auto callback = std::exchange(beforePickup, {}))
        callback();
    auto seen = Observe(aObject);
    if (aBought && seen.stack) // 0x1401c29d9: the buyer owns it before the pickup
        seen.stack->item.owner = {};
    if (seen.held == aObject || seen.inWorld != true || seen.stack != aStack || CountStack(aStack.item) != aObserved)
        return false;
    if (refusePickup)
        return true; // The original ran. The reference and the bag stayed unchanged.
    // 40533 adds the whole list (16052), then deletes the reference. Calling it again would add twice.
    pickups.push_back(aStack);
    bag[aStack.item] += aStack.count;
    ++writes;
    if (twins.contains(aObject))
        loose.erase(twins.at(aObject));
    if (aliasKeeps && aStack.item.HasBinding() && twins.contains(aObject))
        kept[aStack.item.alias] = twins.at(aObject);
    objects.at(aObject) = false;
    ++removals;
    if (reenter)
        reenter();
    return true;
}

int32_t FakeInventory::Adjust(const StackKey& aItem, int32_t aObserved, int32_t aDelta)
{
    if (reader || aItem.HasBinding() || (aDelta > 0 && aItem.RequiresActorState()) || !aItem.WellFormed() || !aDelta ||
        aDelta == INT32_MIN || CountStack(aItem) != aObserved)
        return 0;
    bag[aItem] += aDelta;
    ++adjustments;
    ++writes;
    if (reenter)
        reenter();
    return aDelta;
}
} // namespace Coop
