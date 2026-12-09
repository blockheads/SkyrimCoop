#pragma once

#include <actorstate/ActorAiState.h>
#include <optional>

namespace SceneRefresh
{
// An actor's held state while in a scene, read again: its state now when that differs (none: the same, or not read).
template <class Read> std::optional<ActorAiState> ReadChange(uint32_t aId, const ActorAiState& acHeld, const Read& acRead)
{
    if (!acHeld.Scene)
        return std::nullopt;
    if (auto fresh = acRead(aId); fresh && *fresh != acHeld)
        return fresh;
    return std::nullopt;
}
}
