#pragma once
#include <cstdint>
#include <functional>

struct TESObjectREFR;

namespace Hooks
{
using Dropped = std::function<void(uint32_t)>;
using Dropping = Dropped (*)(const TESObjectREFR*);
void SetDropCallback(Dropping aCallback);
[[nodiscard]] Dropped BeginDrop(const TESObjectREFR* apFrom);
} // namespace Hooks
