#pragma once
#include <holders/HolderTypes.h>
#include <string_view>

namespace Coop
{
struct HolderPort
{
    virtual ~HolderPort() = default;
    virtual void Notify(std::string_view aMessage) = 0;
    // No result while a reader is active. A missing or replaced target has handle zero.
    virtual std::optional<HolderRead> Read(const HolderTarget& aTarget) = 0;
    // Re-resolve, check the exact count, change at most one native stack, then read afresh.
    // A reader wait is possible only BEFORE the native call. No list survives this boundary.
    virtual std::optional<HolderRead> Change(const HolderTarget& aTarget, const HolderEdit& aEdit) = 0;
};
} // namespace Coop
