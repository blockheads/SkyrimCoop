#include <tools/KillMoveRolls.h>

namespace Coop::Dev
{
uint32_t KillMoveRolls::Roll(uint64_t aAttacker, uint64_t aTarget, uint64_t aNowMs,
                             const std::function<uint32_t()>& acDraw) noexcept
{
    std::erase_if(m_entries, [&](const KillRoll& acEntry) { return RollExpired(acEntry, aNowMs); });
    if (const auto held = RememberedRoll(m_entries, aAttacker, aTarget))
        return *held;
    if (DropsOldestRoll(m_entries.size()))
        m_entries.erase(m_entries.begin());
    m_entries.push_back({aAttacker, aTarget, aNowMs, acDraw()});
    return m_entries.back().roll;
}
} // namespace Coop::Dev
