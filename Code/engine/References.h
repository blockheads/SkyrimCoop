#pragma once

#include <cstdint>

struct Actor;

namespace GameplayFormulas
{
float CalculateRealDamage(const Actor* apHittee, float aDamage, bool aDontAdjustDifficulty) noexcept;
}

namespace Settings
{
int32_t* GetDifficulty() noexcept;
float* GetGreetDistance() noexcept;
} // namespace Settings
