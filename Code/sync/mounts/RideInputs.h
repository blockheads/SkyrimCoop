#pragma once
#include <core/Posted.h>
#include <map>
#include <memory>
#include <mounts/MountTypes.h>
#include <mounts/RideCallbacks.h>
#include <mutex>
#include <variant>

namespace Coop
{
// Callbacks pin only this world's input. No game or native object survives in the mailbox.
class RideInputs
{
  public:
    [[nodiscard]] std::optional<RidePress> Begin(WorldId aWorld, ActorLife aRider, ActorLife aHorse);
    void Started(WorldId aWorld, const RidePress& aPress, bool aStarted, std::optional<Interaction> aLink);
    [[nodiscard]] bool Board(WorldId aWorld, ActorLife aHorse, ActorLife aDriver, bool aActivate);
    void Detached(const Detach& aEnd);
    [[nodiscard]] std::optional<ActorLife> Driving(WorldId aWorld) const;

  private:
    friend class Mounts;
    [[nodiscard]] bool ReserveSeat();
    void Close();
    using Horses = std::map<SubjectId, Horse>;
    using Event = std::variant<RideStart, RidePress, Detach>;
    Posted<Event> m_events;
    mutable std::mutex m_lock;
    std::shared_ptr<const Horses> m_horses;
    WorldId m_world{};
    PlayerId m_player{};
    ActorLife m_local;
    std::optional<ActorLife> m_driving;
    uint64_t m_number{}, m_posted{};
    RideDesk m_desk;
};
} // namespace Coop
