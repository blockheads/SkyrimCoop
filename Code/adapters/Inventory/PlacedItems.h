#pragma once
#include <atomic>
#include <inventory/InventoryPort.h>

struct TESObjectREFR;
struct TESForm;
struct PlayerCharacter;
namespace Coop::Native
{
[[nodiscard]] bool ItemBase(const TESForm* apBase);
[[nodiscard]] ItemInfo ReadItem(ItemId aBase, ItemNames aNames = ItemNames::All);
[[nodiscard]] std::optional<SubjectId> Target();
[[nodiscard]] LocalObject InspectPlaced(SubjectId aObject);
[[nodiscard]] TESObjectREFR* ResolvePlacedItem(SubjectId aId);
[[nodiscard]] std::optional<SubjectId> PlacedId(const TESObjectREFR* apObject);
// The item of a placed reference SetDelete (14636) just flagged. A created one is followed as a drop.
[[nodiscard]] std::optional<LooseItem> DeletedPlacement(const TESForm& aForm);

class PlacedItems final : public InventoryPort, public GripPort, public AliasPort, public DropPort
{
  public:
    using Original = void (*)(PlayerCharacter&, TESObjectREFR&, int32_t);
    explicit PlacedItems(Original aOriginal) : m_original(aOriginal)
    {
    }
    // A placed reference whose base comes from its leveled list (XLIB, PickLeveledBase 20232).
    [[nodiscard]] static bool LeveledPlacement(const TESForm* apForm);
    DropPort* Drops() override
    {
        return this;
    }
    std::optional<GroundStack> InspectDrop(NativeDrop aRef) override;
    DropRead PlaceDrop(const LooseItem& aItem, std::optional<NativeDrop> aOriginal) override;
    size_t NameImage() override;
    bool ReleaseDrop(NativeDrop aRef, const Quantity* apWithdraw) override;
    AliasPort* Aliases() override
    {
        return this;
    }
    bool Mark(const StackKey& aItem) override;
    bool AliasGone(const StackKey& aItem) override;
    AliasAccess EditAlias(const AliasEdit& aEdit) override;
    bool WouldSteal(SubjectId aObject) const override;
    [[nodiscard]] ItemInfo DescribeItem(ItemId aBase, ItemNames aNames) override;
    bool Dress(const Quantity& aCarried) override;
    GripPort* Grips() override
    {
        return this;
    }
    void HoldAttempted();
    std::optional<NativeGrip> Hand() override;
    std::optional<Pose> Position(SubjectId aObject) override;
    BodyAccess Place(const Pose& aPose, bool aHeld) override;
    bool Free(SubjectId aObject) override;
    void Grabbed(SubjectId aObject) override;
    bool FreeAll(bool aWorldReplaced) override;
    void ReleaseGrip(NativeGrip aGrip) override;
    std::optional<LooseItem> InspectLoose(SubjectId aObject) override;
    LocalObject Observe(SubjectId aObject) override;
    void MatchRoll(SubjectId aObject, ItemId aPrevious, ItemId aBase) override;
    void RemoveFromWorld(SubjectId aObject) override;
    std::optional<Bag> ReadStacks(ItemId aBase) override;
    std::optional<int32_t> CountStack(const StackKey& aItem) override;
    bool PickUp(SubjectId aObject, const Quantity& aStack, int32_t aObserved, bool aBought) override;
    int32_t Adjust(const StackKey& aItem, int32_t aObserved, int32_t aDelta) override;

  private:
    // Wake only the exact dynamic body supported in this world.
    std::map<SubjectId, uintptr_t> m_supported;
    Original m_original;
    std::atomic<uint64_t> m_press;
};
} // namespace Coop::Native
