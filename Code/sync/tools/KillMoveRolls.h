#pragma once
#include <cstdint>
#include <functional>
#include <tools/rules/Spawning.h>
#include <vector>

namespace Coop::Dev
{
// One roll per attacker and target a second: the idle tree asks each candidate's conditions many times a swing.
struct KillMoveRolls
{
    [[nodiscard]] uint32_t Roll(uint64_t aAttacker, uint64_t aTarget, uint64_t aNowMs,
                                const std::function<uint32_t()>& acDraw) noexcept;

  private:
    std::vector<KillRoll> m_entries;
};
} // namespace Coop::Dev
