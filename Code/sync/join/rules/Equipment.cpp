#include <algorithm>
#include <join/SaveTypes.h>
#include <join/rules/Equipment.h>
#include <map>

namespace Coop
{
namespace
{
int32_t Count(const Bag& aBag, const StackKey& aItem)
{
    const auto it = aBag.find(aItem);
    return it == aBag.end() ? 0 : it->second;
}

// 38901 can drop the wear lock with the worn mark. The quest binding belongs to the carried list.
StackKey Carried(StackKey aItem)
{
    aItem.worn = false;
    aItem.wornLeft = false;
    aItem.cannotWear = false;
    return aItem;
}
} // namespace

std::optional<Bag> ArrivalBag(Bag aSelected, const Bag& aWorld, bool aSameStory)
{
    // A saved outfit can refer to a bound stack, but cannot manufacture that stack in another world.
    Bag wanted;
    for (auto it = aSelected.begin(); it != aSelected.end();)
    {
        const auto& item = it->first;
        if (!item.HasBinding())
        {
            ++it;
            continue;
        }
        if (aSameStory && !item.cannotWear && (item.worn || item.wornLeft))
            wanted.emplace(*it);
        it = aSelected.erase(it);
    }
    for (const auto& [item, count] : aWorld)
    {
        if (!item.HasBinding() || !count)
            continue;
        auto carried = item;
        if (!item.cannotWear)
        {
            carried.worn = false;
            carried.wornLeft = false;
        }
        auto& amount = aSelected[carried];
        if (count < 0 || amount > INT32_MAX - count)
            return {};
        amount += count;
    }
    for (const auto& [item, count] : wanted)
    {
        const auto carried = Carried(item);
        const auto held = aSelected.find(carried);
        if (held == aSelected.end() || count <= 0 || held->second < count)
            continue;
        held->second -= count;
        if (!held->second)
            aSelected.erase(held);
        aSelected[item] += count;
    }
    return aSelected;
}

EquipmentStep DecideEquipment(const Bag& aSelected, const Bag& aObserved, std::optional<size_t> aPrevious,
                              const Bag& aAliases)
{
    EquipmentStep next;
    std::map<StackKey, int64_t> bindings;
    for (const bool removing : {true, false})
    {
        const auto& bag = removing ? aObserved : aSelected;
        const auto& other = removing ? aSelected : aObserved;
        for (const auto& [key, count] : bag)
        {
            if (count < 0 || !key.WellFormed())
                return {EquipmentAction::Unavailable};
            if (!count || !key.RequiresActorState())
                continue;
            const bool worn = key.worn || key.wornLeft;
            if (key.HasBinding() || (!worn && key.cannotWear))
                bindings[worn ? Carried(key) : key] += removing ? -count : count;
            if (!worn || Count(other, key) == count)
                continue;
            if (key.worn && key.wornLeft)
                return {EquipmentAction::Unavailable};

            // Clear all inherited conflicts before dressing. Put the right hand on before the left.
            next.remaining += removing ? 1u : 2u;
            if (next.action == EquipmentAction::Ready ||
                (next.action == EquipmentAction::Equip && next.worn.item.wornLeft && !key.wornLeft))
            {
                next.action = removing ? EquipmentAction::Unequip : EquipmentAction::Equip;
                next.worn = {key, count};
            }
        }
    }
    // No count adjustment can make or remove a bound list or an unworn lock.
    if (std::ranges::any_of(bindings, [](const auto& aRow) { return aRow.second != 0; }))
        return {EquipmentAction::Unavailable};

    // Wearing an alias can move it to a different key. Check the final loose counts before
    // handing the bag to Inventory, which may remove only the unbound surplus.
    if (next.action == EquipmentAction::Ready)
        for (const auto& [item, count] : aAliases)
            if (count < 0 || Count(aSelected, item) < count || Count(aObserved, item) < count)
                return {EquipmentAction::Unavailable};

    if (next.action == EquipmentAction::Equip)
    {
        next.carried.item = Carried(next.worn.item);
        next.carried.count = Count(aObserved, next.carried.item);
        if (next.carried.count >= next.worn.count)
            --next.remaining; // Already carried, so this equip needs just one call.
        else if (next.carried.item.HasBinding())
            return {EquipmentAction::Unavailable};
        else
            next.action = EquipmentAction::Supply;
    }
    // Each issued operation must reduce the bound. A refused add or two pieces displacing one
    // another must never start a loop, even if ordinary counts change between observations.
    if (aPrevious && next.remaining && next.remaining >= *aPrevious)
        return {EquipmentAction::Unavailable};
    return next;
}

bool EquipmentPair::Matches() const
{
    if (carried.count < 0 || carried.item.worn || carried.item.wornLeft || carried.item.cannotWear ||
        worn.item.worn == worn.item.wornLeft || worn.count <= 0 || worn.count > INT16_MAX)
        return false;
    auto expected = carried.item;
    expected.worn = worn.item.worn;
    expected.wornLeft = worn.item.wornLeft;
    expected.cannotWear = worn.item.cannotWear;
    return expected == worn.item;
}

bool EquipmentPair::CanEquip(bool aAmmo) const
{
    return worn.count == 1 || aAmmo;
}
} // namespace Coop
