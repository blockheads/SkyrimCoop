#pragma once
#include <mutex>
#include <travel/TravelTypes.h>

namespace Coop
{
struct TravelPort;
// A callback pins this world's inbox across the original 40438. No engine pointer crosses the boundary.
class TravelGate
{
  public:
    enum class Step : uint8_t
    {
        Wait,
        Run,
        Cancel
    };
    struct Pass
    {
        Step step{};
        uint64_t number{};
        ActionId trip{};
        bool following{};
        bool forced{};
        float hours{};
    };
    struct Pending
    {
        uint64_t number{};
        QueuedMove move;
        bool story{};
    };
    struct Events
    {
        std::optional<Pending> queued;
        std::optional<Pass> arrived;
        bool refused{};
    };

    [[nodiscard]] Pass Before(const QueuedMove& aMove);
    void Moved(Pass aPass);
    void Mirrored(const QueuedMove& aMove);
    void Story(const QueuedMove& aMove);
    void MapRefused();

    void Retire();
    void Close(TravelPort* apPort);
    [[nodiscard]] Events Drain();
    [[nodiscard]] uint64_t Next();
    void Release(uint64_t aNumber, Step aStep, ActionId aTrip = {});
    [[nodiscard]] uint64_t Following(const QueuedMove& aMove, ActionId aTrip);

  private:
    // Copy values only while holding this lock. Never call Skyrim or send a packet under it.
    std::mutex m_mutex;
    uint64_t m_number{};
    std::optional<QueuedMove> m_held;
    Pass m_pass;
    Events m_events;
};
} // namespace Coop
