#pragma once
#include <adapters/Inventory/PlacedOwnership.h>
#include <inventory/DropTypes.h>
#include <fake/FakePlacedItem.h>
#include <functional>
#include <map>
#include <inventory/InventoryPort.h>
#include <set>
#include <string>

namespace Coop
{
struct FakeInventory final : InventoryPort, GripPort, AliasPort, DropPort
{
    DropPort* Drops() override
    {
        return this;
    }
    std::map<NativeDrop, GroundStack> loose;
    std::map<SubjectId, NativeDrop> twins;
    // 13739 rewinds TESDataHandler::nextID when a deleted created reference is collected; 13740 reuses that form.
    std::vector<uint32_t> freeForms;
    DropNames dropNames;
    // A quest's alias can keep its item's reference through a pickup. The next drop lays that one down again.
    bool aliasKeeps{};
    std::map<SubjectId, NativeDrop> kept;
    void ForgetDrops() // A load
    {
        twins.clear();
        freeForms.clear();
        dropNames = {};
    }
    // Console disable + markfordelete on a created drop. When collected, GC frees its handle and rewinds its form.
    void DeleteDrop(SubjectId aObject, bool aCollected = false);
    bool attached{true}, cannotMake{};
    bool sameDropSpace{true};
    int created{}, releasedDrops{}, boundDrops{}, reclaimedDrops{};
    std::optional<GroundStack> InspectDrop(NativeDrop aRef) override;
    DropRead PlaceDrop(const LooseItem& aItem, std::optional<NativeDrop> aOriginal) override;
    bool ReleaseDrop(NativeDrop aRef, const Quantity* apWithdraw) override;
    std::set<SubjectId> imageNames;
    size_t NameImage(SubjectId (*aName)(uint32_t aForm)) override;

    bool grips{true}, aliases{true}, telekinesis{};
    GripPort* Grips() override
    {
        return grips ? this : nullptr;
    }
    AliasPort* Aliases() override
    {
        return aliases ? this : nullptr;
    }
    std::map<SubjectId, bool> objects;
    std::set<SubjectId> removed;
    std::map<SubjectId, Quantity> stacks;
    std::set<SubjectId> leveled;
    int rolled{}; // MatchRoll writes
    std::optional<SubjectId> held;
    Bag bag;
    int releases{}, removals{}, writes{};
    int inspections{}, pickupAttempts{}, adjustments{}, deletes{};
    std::vector<Quantity> pickups;
    bool refusePickup{};
    std::function<void()> beforePickup;
    bool reader{};
    std::function<void()> reenter;
    std::set<ItemId> keys;
    std::map<ItemId, std::string> names{{kGold, "Gold"}};
    std::map<ItemId, int> formReads, nameReads;
    ItemInfo DescribeItem(ItemId aBase, ItemNames aNames) override
    {
        ++formReads[aBase];
        const bool key = keys.contains(aBase);
        if (aNames == ItemNames::None || (aNames == ItemNames::Keys && !key))
            return {key, {}};
        ++nameReads[aBase];
        const auto name = names.find(aBase);
        return {key, name != names.end() ? name->second : std::string{}};
    }
    std::set<SubjectId> forbidden;
    // Placed items with owners, and the player's faction: the production rule (PlacedOwnership.h) decides.
    std::map<SubjectId, FakePlacedItem> placed;
    ItemId faction{};
    [[nodiscard]] bool WouldSteal(SubjectId aObject) const override
    {
        if (const auto found = placed.find(aObject); found != placed.end())
            return Native::PickupTheft(found->second, &faction);
        return forbidden.contains(aObject);
    }
    std::function<void(ItemId)> dressed;
    bool Dress(const Quantity& aCarried) override
    {
        if (reader || CountStack(aCarried.item) != aCarried.count)
            return false;
        auto worn = aCarried.item;
        worn.worn = true;
        --bag[aCarried.item];
        ++bag[worn];
        if (dressed)
            dressed(worn.base);
        return true;
    }
    std::set<StackKey> marked;
    bool Mark(const StackKey& aItem) override
    {
        if (reader)
            return false;
        if (aItem.HasBinding() && bag.contains(aItem) && bag.at(aItem))
            marked.insert(aItem);
        return true;
    }
    SubjectId unreadable{};
    int aliasEdits{};
    bool AliasGone(const StackKey& aItem) override
    {
        for (const auto& [key, count] : bag)
            if (key.alias == aItem.alias && count)
                return false;
        return true;
    }
    AliasAccess EditAlias(const AliasEdit& aEdit) override
    {
        if (reader)
            return AliasAccess::ReadersBusy;
        if (!bag.contains(aEdit.before) || bag.at(aEdit.before) != 1)
            return AliasAccess::Cancelled;
        ++aliasEdits;
        bag.erase(aEdit.before);
        if (aEdit.after)
            bag[*aEdit.after] = 1;
        else
            holders.erase(aEdit.before.alias);
        return AliasAccess::Observed;
    }
    std::map<SubjectId, SubjectId> holders;
    std::map<SubjectId, StackKey> bound;
    int aliasEvents{};
    std::optional<LooseItem> InspectLoose(SubjectId aObject) override;
    uint64_t nativePress{};
    std::optional<NativeGrip> Hand() override
    {
        if (!held || telekinesis || !objects.contains(*held))
            return {};
        return NativeGrip{*held, nativePress};
    }
    std::map<SubjectId, Pose> positions;
    int placements{}, placementAttempts{};
    struct Write
    {
        Pose pose;
        bool held{};
    };
    std::vector<Write> bodyWrites; // Every placement, in order.
    std::set<SubjectId> supported;
    void Gravity(SubjectId aObject)
    {
        if (positions.contains(aObject) && !supported.contains(aObject))
            positions[aObject].z -= 5;
    }
    std::optional<Pose> Position(SubjectId aObject) override
    {
        if (positions.contains(aObject))
            return positions.at(aObject);
        return {};
    }
    BodyAccess Place(const Pose& aPose, bool aHeld) override;
    bool Free(SubjectId aObject) override
    {
        supported.erase(aObject);
        return true;
    }
    int freeAttempts{};
    bool busy{};
    bool FreeAll(bool aWorldReplaced) override
    {
        if (!aWorldReplaced)
        {
            ++freeAttempts;
            if (busy)
                return false;
        }
        supported.clear();
        return true;
    }
    bool TryGrab(SubjectId aObject);
    LocalObject Observe(SubjectId aObject) override;
    void ReleaseGrip(NativeGrip aGrip) override;
    void MatchRoll(SubjectId aObject, ItemId aPrevious, ItemId aBase) override;
    void RemoveFromWorld(SubjectId aObject) override;
    std::optional<int32_t> CountStack(const StackKey& aItem) override;
    std::optional<Bag> ReadStacks(ItemId aBase) override;
    OpenBag menu{};
    [[nodiscard]] OpenBag OpenMenu() const override
    {
        return menu;
    }
    bool PickUp(SubjectId aObject, const Quantity& aStack, int32_t aObserved, bool aBought) override;
    int32_t Adjust(const StackKey& aItem, int32_t aObserved, int32_t aDelta) override;
};
} // namespace Coop
