#pragma once
#include <join/SaveTypes.h>

namespace Coop
{
// Called at the main loop boundary. File pickup and later load observations carry the original key.
struct SavePort
{
    virtual ~SavePort() = default;
    [[nodiscard]] virtual bool CanSave() const = 0;
    [[nodiscard]] virtual bool Save(SaveKey aKey, const std::string& aRecords) = 0;
    [[nodiscard]] virtual LoadResult Load(SaveKey aKey, const NativeSave& aFiles) = 0;
    // Each submitted change invalidates the previous observation.
    [[nodiscard]] virtual bool ApplyCharacter(const CharacterSheet& aSelected) = 0;
    [[nodiscard]] virtual EquipmentRead Equipment() = 0;
    [[nodiscard]] virtual EquipmentAccess Unequip(const Quantity& aWorn) = 0;
    [[nodiscard]] virtual EquipmentAccess Supply(const Quantity& aCarried, const Quantity& aWorn) = 0;
    [[nodiscard]] virtual EquipmentAccess Equip(const Quantity& aCarried, const Quantity& aWorn) = 0;
    [[nodiscard]] virtual bool ApplyPersonal(const PersonalState& aState) = 0;
    virtual void ClearFade() = 0;
};
} // namespace Coop
