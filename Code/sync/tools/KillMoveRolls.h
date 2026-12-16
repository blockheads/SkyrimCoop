#pragma once
#include <cstdint>
#include <functional>
#include <vector>

namespace Coop::Dev
{
// One roll per attacker and target a second: the idle tree asks each candidate's conditions many times a swing.
struct KillMoveRolls
{
    [[nodiscard]] uint32_t Roll(uint64_t aAttacker, uint64_t aTarget, uint64_t aNowMs,
                                const std::function<uint32_t()>& acDraw) noexcept;

  private:
    struct Entry
    {
        uint64_t Attacker;
        uint64_t Target;
        uint64_t AtMs;
        uint32_t Roll;
    };
    std::vector<Entry> m_entries; // a second's, at most kMaxEntries
};
} // namespace Coop::Dev
