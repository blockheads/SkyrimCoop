#pragma once
#include <Values/PairedAction.h>
#include <party/ActivityTypes.h>
#include <death/DeathTypes.h>

namespace Coop
{
[[nodiscard]] inline bool AcceptFall(PlayerId aSender, const ActorFacts& aActor, ActorLife aBody)
{
    return aActor.player && aActor.owner == aSender && aActor.body == aBody && aActor.alive;
}

[[nodiscard]] inline ActorLife PlayerKiller(const ActorFacts& aActor, ActorLife aSeen)
{
    return aActor.player && aActor.body == aSeen ? aSeen : ActorLife{};
}

enum class BodyStep
{
    None,
    Report,
    Revive,
    RemoveRagdoll
};

[[nodiscard]] inline BodyStep DecideBody(LifeStage aStage, bool aReported, bool aReturning, bool aRagdoll)
{
    if (aReturning)
    {
        if (aStage == LifeStage::Dead && !aRagdoll)
            return BodyStep::Revive;
        if (aStage == LifeStage::Alive)
            return BodyStep::RemoveRagdoll;
    }
    else if (!aReported && aStage != LifeStage::Alive)
        return BodyStep::Report;
    return BodyStep::None;
}

[[nodiscard]] inline bool CanWatch(LifeStage aStage, RecoveryStage aStatus, bool aStory)
{
    return aStage == LifeStage::Dead && aStatus != RecoveryStage::Wiped && aStatus != RecoveryStage::Waiting &&
           !aStory;
}

// The actor's current life is the authority, including when a save restores a dead actor.
[[nodiscard]] inline bool CanEndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit)
{
    return aCurrent.body == aVictim && aCurrent.alive && (!apCredit || apCredit->blow.victim == aVictim);
}
} // namespace Coop
