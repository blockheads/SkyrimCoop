#pragma once
#include <fake/FakeCopies.h>
#include <fake/FakeInventory.h>
#include <join/SavePort.h>

namespace Coop::Tests
{
struct FakeSave final : SavePort
{
    FakeSave(FakeInventory& aBag, FakeCopies& aActors) : inventory(aBag), actors(aActors)
    {
    }
    FakeInventory& inventory;
    FakeCopies& actors;
    bool available{true};
    bool refuse{};
    LoadResult result{LoadResult::Loaded};
    int saves{}, loads{}, fades{};
    SaveKey key;
    NativeSave saved, loaded;
    Bag inherited;
    std::function<void()> onSave;
    [[nodiscard]] bool CanSave() const override
    {
        return available;
    }
    [[nodiscard]] bool Save(SaveKey aKey, const std::string& aRecords) override;
    [[nodiscard]] LoadResult Load(SaveKey aKey, const NativeSave& aFiles) override;
    bool refuseEquipment{}, refusePersonal{};
    int characters{}, personal{}, equipmentCalls{};
    std::optional<CharacterSheet> sheet;
    Bag whenPersonal;
    [[nodiscard]] bool ApplyCharacter(const CharacterSheet& aSelected) override;
    [[nodiscard]] EquipmentRead Equipment() override;
    [[nodiscard]] EquipmentAccess Unequip(const Quantity& aWorn) override;
    [[nodiscard]] EquipmentAccess Supply(const Quantity& aCarried, const Quantity& aWorn) override;
    [[nodiscard]] EquipmentAccess Equip(const Quantity& aCarried, const Quantity& aWorn) override;
    [[nodiscard]] bool ApplyPersonal(const PersonalState& aState) override;
    void ClearFade() override
    {
        ++fades;
    }
    void FinishLoad();
};
} // namespace Coop::Tests
