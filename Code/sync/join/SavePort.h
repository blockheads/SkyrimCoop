#pragma once
#include <join/CharacterPort.h>
#include <join/SaveTypes.h>
#include <join/TransferTypes.h>

namespace Coop
{
// Called at the main loop boundary. File pickup and later load observations carry the original key.
struct SavePort
{
    virtual ~SavePort() = default;
    // The ordinary pair Skyrim just loaded. An absent or uncertain match requires a fresh capture.
    [[nodiscard]] virtual SharedImage LoadedWorld()
    {
        return {};
    }
    // An invalid handle means the worker is busy. Prefetch never delays an actual load.
    [[nodiscard]] virtual PendingImage UnpackWorld(SaveTransfer::Stream aStream, SharedImage aBase) = 0;
    [[nodiscard]] virtual bool CanSave() const = 0;
    [[nodiscard]] virtual bool Save(SaveKey aKey, const std::string& aRecords) = 0;
    [[nodiscard]] virtual LoadResult Load(SaveKey aKey, const NativeSave& aFiles) = 0;
    // Each submitted change invalidates the previous observation.
    [[nodiscard]] virtual CharacterPort& Player() = 0;
    [[nodiscard]] virtual EquipmentRead Equipment() = 0;
    [[nodiscard]] virtual EquipmentAccess Unequip(const Quantity& aWorn) = 0;
    [[nodiscard]] virtual EquipmentAccess Supply(const Quantity& aCarried, const Quantity& aWorn) = 0;
    [[nodiscard]] virtual EquipmentAccess Equip(const Quantity& aCarried, const Quantity& aWorn) = 0;
    virtual void ClearFade() = 0;
};
} // namespace Coop
