#pragma once
#include <atomic>
#include <core/Posted.h>
#include <world/ObjectTypes.h>

namespace Coop
{
// Pinned for one native callback. Only values leave the callback.
class WorldInput
{
  public:
    explicit WorldInput(bool aHost) : m_host(aHost)
    {
    }
    [[nodiscard]] bool Hosting() const
    {
        return m_host;
    }
    [[nodiscard]] PressStep Press(const Activation& aPress);
    void Unlock(uint32_t aForm, uint8_t aLevel);
    void Lid(uint32_t aForm, bool aOpen, bool aPlayer = true);
    void Damage(uint32_t aForm, float aHealth);
    void Changed(uint32_t aForm, uint32_t aFields);
    void Created(ObjectAddress aObject);
    void Motion(uint32_t aForm, ObjectMotion aMotion);
    void Animate(uint32_t aForm, std::string aEvent);
    void Touch(const TrapTouch& aTouch);
    void Blow(const TrapBlow& aHit);
    [[nodiscard]] std::vector<ObjectEvent> Drain()
    {
        return m_events.Drain();
    }

  private:
    bool m_host;
    std::atomic<uint32_t> m_lid{};
    Posted<ObjectEvent> m_events;
};
} // namespace Coop
