#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <physics/BodyTypes.h>

// Our collision groups on loose objects' bodies (docs/re/systems/physics.md, "The collision filter"): which game
// simulates a body decides what it meets here. The engine hands out groups counting up from 1; these are far above.
namespace Coop::BodyGroups
{
constexpr uint16_t kPlayed = 0xFFEC; // another game moves it: steered here
// This game moves it: one of these, the same one for bodies that shared a group (a rope's links, a chain's, a
// ragdoll's bones never meet each other: 78553, "same nonzero group").
constexpr uint16_t kMovingFirst = 0xF000;
constexpr uint16_t kMovingLast = 0xFFEB;

// The moving group for a body by the group it had: bodies of one group share one, a body with none its own. A group
// is free again once its last body stops moving (Give): the range never wraps onto one in use.
class MovingGroups
{
  public:
    [[nodiscard]] uint16_t Take(uint16_t aOwn);
    void Give(uint16_t aMoving);
    [[nodiscard]] std::size_t InUse() const noexcept;
    void Clear() noexcept;

  private:
    std::map<uint16_t, uint16_t> m_groups; // own -> moving
    std::map<uint16_t, uint16_t> m_owners; // moving -> own
    std::map<uint16_t, uint32_t> m_users;  // moving -> bodies in it
    uint16_t m_next = kMovingFirst;
};

// Loose objects' layers (CommonLibSSE-NG COL_LAYER): clutter, weapon, props, small and large debris, large clutter.
constexpr bool IsLoose(uint32_t aLayer) noexcept
{
    return aLayer == 4 || aLayer == 5 || aLayer == 10 || aLayer == 19 || aLayer == 20 || aLayer == 29;
}

enum class Meet : uint8_t
{
    kEngine,  // as the engine's filter says
    kCollide,
    kPass,
};

[[nodiscard]] bool IsMoving(uint32_t aGroup) noexcept;
[[nodiscard]] bool WritesMoving(bool aAnyPlayed) noexcept;
[[nodiscard]] Meet Decide(uint32_t aFilterA, uint32_t aFilterB) noexcept;
} // namespace Coop::BodyGroups

namespace Coop
{
enum class PushStep : uint8_t
{
    Native,
    Ignore,
    Touch
};

[[nodiscard]] PushStep CapsulePush(bool aCopy, bool aPlayer, bool aInHand, bool aHeldElsewhere);
[[nodiscard]] bool StillToSleep(uint8_t aMotionType, float aSpeed, float aTurnSpeed) noexcept;
[[nodiscard]] bool HoldKnock(uint8_t aState) noexcept;
// An owner's body is sent from its first frame down. A fall only its graph told of is given up after this.
inline constexpr uint64_t kToldFallMs = 2000;
[[nodiscard]] std::optional<Fall> FollowFall(std::optional<Fall> aFall, const FallFacts& aFacts);
} // namespace Coop
