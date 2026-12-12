#pragma once
#include <copy/CopyPort.h>

struct Actor;

namespace Coop::Native
{
[[nodiscard]] bool CanPaint(Actor* apActor) noexcept;
[[nodiscard]] bool IsPainted(Actor* apActor) noexcept;
[[nodiscard]] bool PaintFace(Actor* apActor, const std::vector<Tints::Entry>& aLayers) noexcept;
} // namespace Coop::Native
