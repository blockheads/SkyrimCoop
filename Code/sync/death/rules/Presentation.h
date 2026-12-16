#pragma once
#include <copy/CopyTypes.h>
#include <death/DeathTypes.h>

namespace Coop
{
[[nodiscard]] bool ReturnsTo(bool aDown, ActorLife aLocal, ActorLife aNext);
// A loaded body still stands when its save recorded a death.
[[nodiscard]] bool NeedsNativeDeath(LifeStage aStage);
[[nodiscard]] ActorLife FallKiller(ActorLife aObserved, ActorLife aReported);

// Only the registration present at the event may perform it. A later model starts as a corpse.
[[nodiscard]] std::optional<ActorKey> WitnessedFall(ActorLife aFallen, const Representation* apRow);
[[nodiscard]] std::optional<ActorKey> WitnessedKill(const ActorRecord& aDead, const Representation* apRow);
[[nodiscard]] bool RecordsCorpse(PlayerId aHere, const ActorRecord& aRecord);
enum class CorpseStep : uint8_t
{
    Wait,
    Play,
    Rest
};
[[nodiscard]] CorpseStep ShowCorpse(ActorLife aBody, const std::optional<ActorKey>& aLive, uint64_t aShown,
                                    const Representation* apRow, bool aPaired);

enum class BodyDisplay : uint8_t
{
    Keep,
    Hold,
    Hide,
    Release,
    Show
};
struct DisplayFacts
{
    LifeStage stage{};
    bool down{};
    bool returning{};
    bool held{};
    bool hidden{};
    bool ash{};
};
[[nodiscard]] BodyDisplay DisplayBody(const DisplayFacts& aFacts);

[[nodiscard]] bool StoryHoldsView(bool aCamera, bool aScene, bool aMovementHeld);
[[nodiscard]] std::optional<ActorKey> Watchable(const Representation& aRow, PlayerId aHere);
[[nodiscard]] bool KeepsWatching(const std::optional<ActorKey>& aShown, const Representation* apRow, int aDirection);

[[nodiscard]] constexpr bool WeighsRagdoll(bool aPlayer, bool aDead)
{
    return aPlayer && aDead;
}
// A fresh process drops the command list, so a summoner stands up in the one it has.
enum class Revival : uint8_t
{
    Fresh,
    KeepProcess
};
[[nodiscard]] constexpr Revival DecideRevival(bool aCommands)
{
    return aCommands ? Revival::KeepProcess : Revival::Fresh;
}
} // namespace Coop
