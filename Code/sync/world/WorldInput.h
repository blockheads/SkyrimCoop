#pragma once
#include <atomic>
#include <core/Posted.h>
#include <string_view>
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
    void FinishLocal(const Activation& aBefore, const Activation& aAfter);
    void Lid(uint32_t aForm, bool aOpen);
    void Closed(uint32_t aForm);
    void Damage(uint32_t aForm, float aHealth);
    [[nodiscard]] bool Console(std::string_view aFunction, std::string_view aLine, uint32_t aTarget,
                               bool (*aLeveledNpc)(uint32_t) = nullptr);
    void MoveNpc(const NpcMove& aMove)
    {
        if (!m_host)
            m_events.Post(aMove);
    }
    void Loaded(uint32_t aCell);
    void Changed(uint32_t aForm, uint32_t aFields);
    void Visual(VisualCue aCue);
    void Wrote(GlobalWrite aWrite);
    void Created(ObjectAddress aObject, ObjectOrigin aOrigin = ObjectOrigin::Placed);
    void Animate(uint32_t aForm, std::string aEvent);
    void Touch(const TrapTouch& aTouch);
    void Blow(const TrapBlow& aHit);
    [[nodiscard]] std::vector<ObjectEvent> Drain()
    {
        return m_events.Drain();
    }

  private:
    bool m_host;
    std::atomic<uint32_t> m_lid;
    Posted<ObjectEvent> m_events;
};
} // namespace Coop
