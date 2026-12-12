#pragma once
#include <atomic>
#include <core/Posted.h>
#include <mutex>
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
    [[nodiscard]] bool Console(std::string_view aFunction, std::string_view aLine, uint32_t aTarget);
    void MoveNpc(const NpcMove& aMove)
    {
        if (!m_host)
            m_events.Post(aMove);
    }
    [[nodiscard]] bool PlaceMarker(MarkerStack aStack, ActorLife aPlayer, uint32_t aBase);
    [[nodiscard]] bool HideMarker(MarkerStack aStack, uint32_t aForm);
    [[nodiscard]] std::optional<MarkerRequest> WaitingMarker();
    void ReturnedMarker(uint32_t aForm);
    [[nodiscard]] std::optional<MarkerRequest> CloseMarkers();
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
    // One personal script can await a static at a time. No VM calls or posts under this leaf lock.
    std::mutex m_lock;
    MarkerRequest m_marker;
    uint32_t m_ticket{}, m_form{};
    std::atomic_bool m_waiting{};
    bool m_closed{};
    bool m_host;
    std::atomic<uint32_t> m_lid;
    Posted<ObjectEvent> m_events;
};
} // namespace Coop
