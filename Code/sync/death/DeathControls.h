#pragma once
#include <Values/Identity.h>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace Coop
{
// 68545 can run on a script thread. Remember what that call wanted even when the death still holds it.
class DeathControls
{
  public:
    [[nodiscard]] bool BlockStage(bool aPlayer, bool aLocal, uint32_t aStage);
    [[nodiscard]] bool Ash() const
    {
        return m_ash.load();
    }
    [[nodiscard]] bool ClearAsh()
    {
        return Ash() && m_ash.exchange(false);
    }
    void Killed(ActorLife aKiller);
    [[nodiscard]] ActorLife Killer() const;
    void Take(uint32_t aEnabled, uint32_t aMask);
    [[nodiscard]] uint32_t Filter(uint32_t aFlags, bool aEnable);
    [[nodiscard]] bool Held(uint32_t aFlags) const;
    [[nodiscard]] uint32_t WithoutDeath(uint32_t aEnabled) const;
    [[nodiscard]] uint32_t Release();

  private:
    std::atomic<bool> m_ash{};
    mutable std::mutex m_mutex;
    ActorLife m_killer{};
    uint32_t m_mask{};
    uint32_t m_wanted{};
};
} // namespace Coop
