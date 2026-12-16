#pragma once
#include <travel/TravelPort.h>

struct PlayerCharacter;

namespace Coop::Native
{
class ActorCopies;
enum class IgnoredMove : uint8_t
{
    Absolute,
    Marker,
    Mover
};
struct MoveIssues
{
    uint64_t absolute{}, marker{}, mover{}, recalls{};
};
void CountIgnored(IgnoredMove aWhy);
[[nodiscard]] MoveIssues ReadMoveIssues();
[[nodiscard]] std::optional<QueuedMove> QueuedTravel(const PlayerCharacter& aPlayer);
void CancelTravel(PlayerCharacter& aPlayer);

class PlayerTravel final : public TravelPort, public TravelCompanions
{
  public:
    explicit PlayerTravel(ActorCopies& aActors) : m_actors(aActors)
    {
    }
    [[nodiscard]] std::optional<Destination> Here() const override;
    [[nodiscard]] Landscape Loaded() const override;
    [[nodiscard]] std::optional<Destination> Marker(uint32_t aHandle) const override;
    [[nodiscard]] std::optional<TravelConditions> Conditions() const override;
    [[nodiscard]] MoveAttempt Follow(const Destination& aTarget, TravelCell aCell) override;
    void MissingDestination(const Destination& aTarget) override;
    [[nodiscard]] bool Riding() const override;
    [[nodiscard]] bool Align(const Destination& aTarget) override;
    void Departing(const TravelSignal& aSignal) override;
    void CancelIfQueued(const QueuedMove& aMove) override;
    void Arriving(const Destination& aTarget) override;

  private:
    ActorCopies& m_actors;
};
} // namespace Coop::Native
