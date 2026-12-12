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
    // Restore equipment and quest bindings, then return the actual bag for ordinary count corrections.
    // A missing observation keeps installation pending. Repeated calls must be safe.
    [[nodiscard]] virtual std::optional<Bag> RestoreActorStacks(const Bag& aSelected) = 0;
    virtual void ClearFade() = 0;
};
} // namespace Coop
