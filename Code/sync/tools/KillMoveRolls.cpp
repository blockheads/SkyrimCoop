#include <algorithm>
#include <tools/KillMoveRolls.h>

namespace Coop::Dev
{
uint32_t KillMoveRolls::Roll(uint64_t aAttacker, uint64_t aTarget, uint64_t aNowMs,
                             const std::function<uint32_t()>& acDraw) noexcept
{
    constexpr uint64_t cHoldMs = 1000;
    constexpr size_t cMaxEntries = 64;
    std::erase_if(m_entries, [&](const Entry& acEntry) { return aNowMs - acEntry.AtMs >= cHoldMs; });
    for (const auto& cEntry : m_entries)
        if (cEntry.Attacker == aAttacker && cEntry.Target == aTarget)
            return cEntry.Roll;
    if (m_entries.size() >= cMaxEntries)
        m_entries.erase(m_entries.begin());
    m_entries.push_back({aAttacker, aTarget, aNowMs, acDraw()});
    return m_entries.back().Roll;
}
} // namespace Coop::Dev
