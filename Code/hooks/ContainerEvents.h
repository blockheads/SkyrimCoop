#pragma once
#include <cstdint>

namespace ContainerEvents
{
// Both callbacks can run inside an engine write. Pass form ids only.
using Moved = void (*)(uint32_t aFrom, uint32_t aTo, uint32_t aBase);
using Equipped = void (*)(uint32_t aActor, uint32_t aBase);
void Configure(Moved aMoved, Equipped aEquipped) noexcept;
void Start() noexcept;
void Stop() noexcept;
} // namespace ContainerEvents
