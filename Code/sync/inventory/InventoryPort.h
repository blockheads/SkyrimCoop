#pragma once
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>
#include <string>

namespace Coop
{
struct AliasPort
{
    virtual ~AliasPort() = default;
    // Tag the existing bound list, preserving a quest's own name. False while a reader is active.
    virtual bool Mark(const StackKey& aItem) = 0;
    // An unsupported list omitted by ReadStacks is not a confirmed removal.
    virtual bool AliasGone(const StackKey& aItem) = 0;
    // Recheck the exact list immediately before modifying it. Never replace an alias by a plain stack.
    virtual AliasAccess EditAlias(const AliasEdit& aEdit) = 0;
};

struct GripPort
{
    virtual ~GripPort() = default;
    virtual std::optional<NativeGrip> Hand() = 0;
    virtual std::optional<Pose> Position(SubjectId aObject) = 0;
    // No native hand may be driving this reference while applying a remote position.
    virtual BodyAccess Place(const Pose& aPose, bool aHeld) = 0;
    virtual bool Free(SubjectId aObject) = 0;
    // Tell this game's scripts that a player took the reference in hand.
    virtual void Grabbed(SubjectId aObject) = 0;
    // Between frames only. A new world invalidates all saved body identities.
    virtual bool FreeAll(bool aWorldReplaced) = 0;
    virtual void ReleaseGrip(NativeGrip aGrip) = 0;
};

struct DropPort
{
    virtual ~DropPort() = default;
    virtual std::optional<GroundStack> InspectDrop(NativeDrop aRef) = 0;
    // Reuse the original or the loaded image. Only a third game needs to make a new reference.
    virtual DropRead PlaceDrop(const LooseItem& aItem, std::optional<NativeDrop> aOriginal) = 0;
    // Withdraw only the exact original. A refused binding returns by pickup with its real list.
    virtual bool ReleaseDrop(NativeDrop aRef, const Quantity* apWithdraw) = 0;
    // After a world replacement: name each save-created item reference no drop holds. Returns how many.
    virtual size_t NameImage() = 0;
};

enum class ItemNames : uint8_t
{
    None,
    Keys,
    All
};

struct ItemInfo
{
    bool key{};
    std::string name;
};

struct InventoryPort
{
    virtual ~InventoryPort() = default;
    virtual DropPort* Drops()
    {
        return nullptr;
    }
    virtual AliasPort* Aliases()
    {
        return nullptr;
    }
    virtual GripPort* Grips()
    {
        return nullptr;
    }
    [[nodiscard]] virtual bool WouldSteal(SubjectId aObject) const = 0;
    // One form lookup. Bulk checks and ordinary pickups can skip native display names.
    [[nodiscard]] virtual ItemInfo DescribeItem(ItemId aBase, ItemNames aNames) = 0;
    // Equip the observed garment without a wear lock. False only while the call must wait.
    virtual bool Dress(const Quantity& aCarried) = 0;
    // The host reads the placed reference on the serial thread before awarding it.
    virtual std::optional<LooseItem> InspectLoose(SubjectId aObject) = 0;
    virtual LocalObject Observe(SubjectId aObject) = 0;
    // Only a placed leveled item can take the host's base. Recheck the original base at the write.
    virtual void MatchRoll(SubjectId aObject, ItemId aPrevious, ItemId aBase) = 0;
    virtual void RemoveFromWorld(SubjectId aObject) = 0;
    virtual std::optional<int32_t> CountStack(const StackKey& aItem) = 0;
    // Every stack of this base, including changed ownership and worn flags. An unavailable read is not an empty bag.
    // An empty base requests a whole bag at admission or menu close.
    virtual std::optional<Bag> ReadStacks(ItemId aBase = {}) = 0;
    // Recheck the menu, the live reference, its stack and the bag. True means 40533 was called, even on native refusal.
    virtual bool PickUp(SubjectId aObject, const Quantity& aStack, int32_t aObserved, bool aBought) = 0;
    // Return the signed amount sent to Skyrim, zero when no write ran. A script can use the item inside the call.
    // Refuse an active reader. Re-resolve and check the observed count before writing.
    virtual int32_t Adjust(const StackKey& aItem, int32_t aObserved, int32_t aDelta) = 0;
};
} // namespace Coop
