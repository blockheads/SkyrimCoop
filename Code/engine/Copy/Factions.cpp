// A copy is in its owner's factions at its owner's ranks (conditions, crime and combat read them). Read when a faction
// write names the actor (FactionEvents' hooks: the engine raises no event of its own).
#include <Copy/Rows.h>

#include <Actor.h>
#include <actorstate/FactionsChangeEvent.h>
#include <Breadcrumbs.h>
#include <Structs/Factions.h>

namespace
{
Factions ReadFactions(OwnedRef aOwner)
{
    return aOwner->GetFactions();
}

Applied ApplyFactions(CopyRef aCopy, const Factions& acFactions)
{
    Breadcrumbs::Record("SetActorFactions", aCopy->formID);
    aCopy->SetFactions(acFactions);
    return Applied::Done;
}

const CopyRow s_factions = Follows<RecordKind::kFactions>(Actors, On<FactionsChangeEvent>, &ReadFactions, &ApplyFactions);
} // namespace
