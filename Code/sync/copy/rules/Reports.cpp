#include <copy/rules/Attributes.h>
#include <copy/rules/Reports.h>

namespace Coop
{
bool ReportsActor(const CopyView& aView, const ActorSource& aSource)
{
    if (!aSource.handle && aSource.body != aView.local)
        return false;
    const auto row = aView.actors.find(aSource.body.actor);
    return row != aView.actors.end() && MatchesLife(&row->second, aSource.body) &&
           row->second.record.owner == aView.here;
}

uint32_t ReportedForm(const ActorSource& aSource)
{
    return aSource.handle ? aSource.form : 0x14u;
}

std::optional<ValueRead> FirstValueRead(PlayerId aHere, const Representation& aHeld, const ActorRecord& aNext)
{
    if (aNext.owner != aHere || MatchesLife(&aHeld, aNext.actor.body))
        return {};
    // Every game has an NPC's base values already. A player's copy has a base of its own.
    return ValueRead{SharedValues(aNext.player), !aNext.player};
}

std::optional<ValueRead> NextValueRead(const ValueRead* apMissed, const AttributeMask* apWritten, bool aPlayer)
{
    // Retry just the missed values. A reset to the base is significant after the first sample.
    auto read = apMissed ? *apMissed : ValueRead{};
    if (apWritten)
        read.mask |= *apWritten & SharedValues(aPlayer);
    return read.mask.any() ? std::optional{read} : std::nullopt;
}

bool ReadsFactions(const ActorFactions* apSent, ActorLife aBody, bool aChanged)
{
    return aChanged || !apSent || apSent->body != aBody;
}

bool SendsFactions(const ActorFactions* apSent, const ActorFactions& aNow)
{
    return !apSent || *apSent != aNow;
}

CaptureStep DecideCapture(const CopyView& aView, bool aAccepting, uint64_t aNow, uint64_t aDue)
{
    constexpr uint64_t kInterval = 100;
    if (!aAccepting || aNow < aDue)
        return {.due = aDue};
    return {true, aView.here == aView.host, aNow + kInterval};
}

PopulationStage AfterPlayerLife(PopulationStage aStage, const CopyView& aView)
{
    return aStage == PopulationStage::Waiting && aView.here != aView.host ? PopulationStage::Adopting : aStage;
}

bool HidesPopulation(PopulationStage aStage, bool aAccepting)
{
    return aStage == PopulationStage::Adopting && aAccepting;
}

std::map<SubjectId, Resident> AnnouncedNpcs(PopulationStage aStage, const CopyView& aView)
{
    std::map<SubjectId, Resident> known;
    if (aStage != PopulationStage::Waiting)
        return known;
    for (const auto& [id, row] : aView.actors)
        if (!row.record.player)
            known.emplace(id, Resident{{row.record.actor.body}, row.record.actor});
    return known;
}

std::optional<Gaze> CensusGaze(const NpcObservation& aSeen, const ActorLook* apLook, const Resident* apKnown)
{
    // The look was sampled for the previous census. A new life or handle starts without one.
    if (!aSeen.actor || !apLook || !apKnown || apKnown->source.body != apLook->body ||
        apKnown->source.handle != aSeen.handle || apKnown->report.state.dead)
        return {};
    return apLook->gaze;
}

bool LivingTeammate(const Resident& aNpc)
{
    return aNpc.teammate && !aNpc.report.state.dead;
}

JoinPlan DecideJoin(PlayerId aHost, PlayerId aPlayer, bool aHasImage)
{
    // The native arrival image already contains the actor reports.
    return {.records = !aHasImage, .ownLife = aPlayer != aHost};
}

bool AcceptValues(PlayerId aSender, const ActorRole* apRole, const ActorRecord* apRecord,
                  const AttributeChanges& aChange)
{
    return apRecord && AcceptValues(aSender, apRole, aChange);
}

bool AcceptFactions(PlayerId aSender, const ActorRole* apRole, const ActorRecord* apRecord,
                    const ActorFactions& aChange)
{
    return apRecord && AcceptFactions(aSender, apRole, aChange);
}
} // namespace Coop
