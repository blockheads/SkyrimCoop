// A copy is in its owner's factions at its owner's ranks (conditions, crime and combat read them). Read when a faction
// write names the actor (FactionEvents' hooks: the engine raises no event of its own).
#include <Copy/Rows.h>

#include <Actor.h>
#include <ActorStateCalls.h>
#include <actorstate/FactionsChangeEvent.h>
#include <Bridges/BridgeTrail.h>
#include <actorstate/FactionsPart.h>

namespace
{
FactionsPart ReadFactions(OwnedRef aOwner)
{
    return ActorStateCalls::GetFactions(*aOwner.Get());
}

Applied ApplyFactions(CopyRef aCopy, const FactionsPart& acFactions)
{
    BridgeTrail::Record("SetActorFactions", aCopy->formID);
    ActorStateCalls::SetFactions(*aCopy.Get(), acFactions);
    return Applied::Done;
}

const CopyRow s_factions = Follows<RecordKind::kFactions>(Actors, On<FactionsChangeEvent>, &ReadFactions, &ApplyFactions);
} // namespace
