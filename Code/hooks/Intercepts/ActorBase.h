#pragma once
#include <cstdint>

namespace Hooks
{
using ActorBaseChange = void (*)(uint32_t aForm, uint32_t aFlags, bool aRecorded) noexcept;
void SetActorBaseChangeCallback(ActorBaseChange aCallback) noexcept;
} // namespace Hooks
