#include <death/rules/Presentation.h>
#include <death/rules/Recovery.h>

namespace Coop
{
bool ReturnsTo(bool aDown, ActorLife aLocal, ActorLife aNext)
{
    return aDown && NextLife(aLocal) == aNext;
}

bool NeedsNativeDeath(LifeStage aStage)
{
    return aStage == LifeStage::Alive;
}

ActorLife FallKiller(ActorLife aObserved, ActorLife aReported)
{
    return aObserved != ActorLife{} ? aObserved : aReported;
}

std::optional<ActorKey> WitnessedFall(ActorLife aFallen, const Representation* apRow)
{
    if (!apRow || !apRow->record.player || apRow->record.actor.body != aFallen)
        return {};
    return apRow->binding;
}

std::optional<ActorKey> WitnessedKill(const ActorRecord& aDead, const Representation* apRow)
{
    // A player's fall has its own notice. An NPC's live registration sees the kill once.
    if (aDead.player || !apRow || !apRow->binding || apRow->binding->body != aDead.actor.body)
        return {};
    return apRow->binding;
}

bool RecordsCorpse(PlayerId aHere, const ActorRecord& aRecord)
{
    return aRecord.owner != aHere && aRecord.actor.state.dead;
}

CorpseStep ShowCorpse(ActorLife aBody, const std::optional<ActorKey>& aLive, uint64_t aShown,
                      const Representation* apRow, bool aPaired)
{
    if (!apRow || !apRow->record.actor.state.dead || aPaired)
        return CorpseStep::Wait;
    const auto& binding = apRow->binding;
    if (!binding || binding->body != aBody || !binding->model || binding->registration == aShown)
        return CorpseStep::Wait;
    return aLive == binding ? CorpseStep::Play : CorpseStep::Rest;
}

BodyDisplay DisplayBody(const DisplayFacts& aFacts)
{
    if (aFacts.down)
        return aFacts.stage == LifeStage::Dead && !aFacts.returning && aFacts.ash && !aFacts.hidden ? BodyDisplay::Hide
                                                                                                    : BodyDisplay::Hold;
    if (aFacts.held)
        return BodyDisplay::Release;
    // The ash script can finish after the revival.
    return aFacts.stage == LifeStage::Alive && aFacts.ash ? BodyDisplay::Show : BodyDisplay::Keep;
}

bool StoryHoldsView(bool aCamera, bool aScene, bool aMovementHeld)
{
    return aCamera || aScene || aMovementHeld;
}

std::optional<ActorKey> Watchable(const Representation& aRow, PlayerId aHere)
{
    const auto& record = aRow.record;
    if (!record.player || record.owner == aHere || record.actor.state.dead || !aRow.binding || !aRow.binding->model ||
        aRow.binding->body != record.actor.body)
        return {};
    return aRow.binding;
}

bool KeepsWatching(const std::optional<ActorKey>& aShown, const Representation* apRow, int aDirection)
{
    return !aDirection && aShown && apRow && !apRow->record.actor.state.dead && apRow->binding == aShown;
}
} // namespace Coop
