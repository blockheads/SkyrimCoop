#pragma once

#include <Interface/FxDelegateArgs.h>

#include <cstdint>
#include <optional>

namespace GFxArray
{
// A value read from Scaleform let go (ObjectRelease for a managed one), and cleared.
void Release(GFxValue& aValue) noexcept;
} // namespace GFxArray
