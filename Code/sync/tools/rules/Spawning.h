#pragma once
#include <copy/CopyTypes.h>
#include <optional>
#include <span>
#include <tools/DeveloperTypes.h>

namespace Coop
{
enum class SpawnPlace : uint8_t
{
    Nowhere,
    Local,
    Copy
};
[[nodiscard]] SpawnPlace DecideSpawn(ActorLife aAt, ActorLife aLocal, const Representation* apRow);
} // namespace Coop

namespace Coop::Dev
{
struct KillRoll
{
    uint64_t attacker{};
    uint64_t target{};
    uint64_t atMs{};
    uint32_t roll{};
};
[[nodiscard]] bool CanKillMove(const KillMoveFacts& aFacts);
// No answer means the callback must obtain one cached random draw and complete the check.
[[nodiscard]] std::optional<bool> BeforeAttackRoll(bool aOriginal, std::optional<uint8_t> aChance,
                                                   const std::optional<KillMoveFacts>& aFacts);
// The idle tree asks about each candidate many times a swing. One roll must answer them all.
[[nodiscard]] bool RollExpired(const KillRoll& aRoll, uint64_t aNowMs);
[[nodiscard]] std::optional<uint32_t> RememberedRoll(std::span<const KillRoll> aRolls, uint64_t aAttacker,
                                                     uint64_t aTarget);
[[nodiscard]] bool DropsOldestRoll(size_t aRolls);
} // namespace Coop::Dev
