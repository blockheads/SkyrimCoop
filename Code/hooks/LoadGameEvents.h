#pragma once
#include <cstdint>

namespace LoadGameEvents
{
using WorldChanged = void (*)();
using Appeared = void (*)(uint32_t);
void Configure(WorldChanged aWorldChanged, Appeared aAppeared) noexcept;
void Start() noexcept;
void Stop() noexcept;
}
