#include <death/DeathControls.h>
#include <death/rules/CriticalStage.h>
#include <death/rules/Spectating.h>

namespace Coop
{
bool DeathControls::BlockStage(bool aPlayer, bool aLocal, uint32_t aStage)
{
    if (CriticalStage::Takes(aPlayer, aStage))
        return false;
    // The script zeroes alpha before the end stage. Let the game thread check
    // whether the body still lies dead or has already returned.
    if (aLocal && CriticalStage::RemovesBody(aStage))
        m_ash = true;
    return true;
}

void DeathControls::Killed(ActorLife aKiller)
{
    const std::lock_guard lock(m_mutex);
    m_killer = aKiller;
}

ActorLife DeathControls::Killer() const
{
    const std::lock_guard lock(m_mutex);
    return m_killer;
}

void DeathControls::Take(uint32_t aEnabled, uint32_t aMask)
{
    const std::lock_guard lock(m_mutex);
    m_mask = aMask;
    m_wanted = aEnabled & aMask;
}

uint32_t DeathControls::Filter(uint32_t aFlags, bool aEnable)
{
    const std::lock_guard lock(m_mutex);
    m_wanted = RequestedControls(m_wanted, aFlags & m_mask, aEnable);
    return aEnable ? ReleaseControls(aFlags, m_mask) : aFlags;
}

bool DeathControls::Held(uint32_t aFlags) const
{
    const std::lock_guard lock(m_mutex);
    return (m_mask & aFlags & ~m_wanted) != 0;
}

uint32_t DeathControls::WithoutDeath(uint32_t aEnabled) const
{
    const std::lock_guard lock(m_mutex);
    return (aEnabled & ~m_mask) | (m_wanted & m_mask);
}

uint32_t DeathControls::Release()
{
    const std::lock_guard lock(m_mutex);
    m_mask = 0;
    m_killer = {};
    return m_wanted;
}
} // namespace Coop
