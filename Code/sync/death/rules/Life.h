#pragma once
#include <Values/PairedAction.h>
#include <death/DeathTypes.h>
#include <party/ActivityTypes.h>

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

// Duration, direct dispels and loss of the commanded actor are separate native end conditions.
[[nodiscard]] constexpr bool KeepSummon(bool aPlayerSummon, bool aDispelAll, bool aReturningCaster)
{
    return aPlayerSummon && (!aDispelAll || aReturningCaster);
}

// 37321 leaves the killer of the last death recorded, and EndKillMove 38614 kills whoever has one.
[[nodiscard]] constexpr bool KeepKiller(bool aDead)
{
    return aDead;
}

enum class BodyStep : uint8_t
{
    None,
    Report,
    Revive,
    RemoveRagdoll
};

// A return revives on its own landing, before Skyrim's next animation step: 37996 keeps a dead reference on its
// ragdoll. The host's next life then ends the fall.
[[nodiscard]] inline BodyStep DecideBody(LifeStage aStage, FallStage aFall, bool aRagdoll)
{
    if (aFall == FallStage::Landed || aFall == FallStage::Returning)
    {
        if (aStage == LifeStage::Dead && !aRagdoll)
            return BodyStep::Revive;
        if (aStage == LifeStage::Alive && aFall == FallStage::Returning)
            return BodyStep::RemoveRagdoll;
    }
    else if (aFall == FallStage::None && aStage != LifeStage::Alive)
        return BodyStep::Report;
    return BodyStep::None;
}

[[nodiscard]] inline bool CanWatch(LifeStage aStage, RecoveryStage aStatus, bool aStory)
{
    return aStage == LifeStage::Dead && aStatus != RecoveryStage::Wiped && aStatus != RecoveryStage::Waiting && !aStory;
}

// The actor's current life is the authority, including when a save restores a dead actor.
[[nodiscard]] inline bool CanEndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit)
{
    return aCurrent.body == aVictim && aCurrent.alive && (!apCredit || apCredit->blow.victim == aVictim);
}
} // namespace Coop
