#pragma once
#include <cstdint>

struct TESObjectREFR;

namespace ContainerEvents
{
// Both callbacks can run inside an engine write. The actor is borrowed only for this call.
using Moved = void (*)(uint32_t aFrom, uint32_t aTo, uint32_t aBase);
using Equipped = void (*)(const TESObjectREFR* apActor, uint32_t aBase);
void Configure(Moved aMoved, Equipped aEquipped) noexcept;
void Start() noexcept;
void Stop() noexcept;
} // namespace ContainerEvents
