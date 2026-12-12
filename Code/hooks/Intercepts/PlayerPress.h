#pragma once
#include "../../engine/RuntimeVersion.h"
#include "../Hooks/CallSite.h"

namespace Hooks
{
// Patching just this E8 leaves direct, Papyrus and nested ActivateRef calls in Skyrim.
[[nodiscard]] inline uint8_t* PlayerPressCall(uint8_t* apPick, uintptr_t aActivate)
{
    if (!SkyrimRuntime::PickActivateCall || !apPick || !aActivate)
        return nullptr;
    auto* site = apPick + SkyrimRuntime::PickActivateCall;
    return CallTarget(site) == aActivate ? site : nullptr;
}
} // namespace Hooks
