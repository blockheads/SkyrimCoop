#pragma once
#include <travel/TravelTypes.h>

namespace Coop
{
// One signal at departure, before the native move. Mounts and followers can react independently.
struct TravelCompanions
{
    virtual ~TravelCompanions() = default;
    virtual void Departing(const TravelSignal& aSignal) = 0;
};

// Frame boundary only. A submitted MoveTo is still a queued move until 40438 runs it.
struct TravelPort
{
    virtual ~TravelPort() = default;
    [[nodiscard]] virtual std::optional<Destination> Here() const = 0;
    [[nodiscard]] virtual Landscape Loaded() const = 0;
    [[nodiscard]] virtual std::optional<Destination> Marker(uint32_t aHandle) const = 0;
    [[nodiscard]] virtual std::optional<TravelConditions> Conditions() const = 0;
    [[nodiscard]] virtual MoveAttempt Follow(const Destination& aTarget, TravelCell aCell) = 0;
    virtual void MissingDestination(const Destination& aTarget) = 0;
    [[nodiscard]] virtual bool Riding() const = 0;
    [[nodiscard]] virtual bool Align(const Destination& aTarget) = 0;
    virtual void CancelIfQueued(const QueuedMove& aMove) = 0;
    virtual void Arriving(const Destination& aTarget) = 0;
};
} // namespace Coop
