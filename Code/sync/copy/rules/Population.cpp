#include <copy/rules/Population.h>
#include <core/rules/Location.h>

namespace Coop
{
bool NameCache::Keep(bool aWrittenByCopy) const
{
    return aWrittenByCopy && !message && !quest && instance == -2;
}

bool SceneQuery::FromReport() const
{
    // A host scene can put a guest's body in a role, including a forced greeting.
    return guest || !player;
}

BaseReload DecideBaseReload(bool aHasModel, bool aQueued, bool aDisabled) noexcept
{
    if (aQueued)
        return BaseReload::AfterLoad;
    return aHasModel && !aDisabled ? BaseReload::Now : BaseReload::None;
}

SubjectId PlayerSubject(PlayerId aPlayer)
{
    return aPlayer == PlayerId{} ? SubjectId{} : SubjectId{(1ULL << 32) | static_cast<uint32_t>(aPlayer)};
}

CopyKind KindOf(const ActorRecord& aRecord)
{
    if (aRecord.player)
        return CopyKind::Player;
    return aRecord.actor.body.actor < SubjectId{0xff000000} ? CopyKind::Placed : CopyKind::Created;
}

ActorMode DecideActorMode(bool aGuest, bool aPlayer, bool aRegistered)
{
    if (aRegistered)
        return ActorMode::Copy;
    return aGuest && !aPlayer ? ActorMode::Hidden : ActorMode::Local;
}

ActorStep DecideActorStep(ActorJob aJob, ActorMode aMode, bool aDriving, bool aFollowing)
{
    // A local rider takes over at once, even while the last remote pose is still published.
    if (aDriving)
        return ActorStep::Native;
    if (aFollowing || aMode == ActorMode::Hidden)
        return ActorStep::Suppress;
    if (aMode == ActorMode::Local)
        return ActorStep::Native;
    return aJob == ActorJob::Update ? ActorStep::MaintainCopy : ActorStep::KeepIdle;
}

bool TakesPackage(ActorStep aChoose, bool aEmptySlot, bool aIdle)
{
    // Nothing replaces a copy's idle package. Skyrim reads a slot it has just filled unchecked (39187).
    return aChoose != ActorStep::KeepIdle || aEmptySlot || aIdle;
}

bool ReadDeparture(const ActorSource& aSource, bool aReplaced)
{
    return !aReplaced && aSource.handle && aSource.form && aSource.form < 0xff000000 &&
           NpcSubject(aSource.form) == aSource.body.actor;
}

NpcDeparture LastKnownPlace(ActorLife aBody, const NpcDeparture& aDeparture)
{
    if (aBody.actor >= SubjectId{0xff000000} || aBody.actor == SubjectId{kPlayerRef})
        return {};
    if (aDeparture.disabled)
        return {.disabled = true};
    return aDeparture.place && ValidLocation(*aDeparture.place) ? aDeparture : NpcDeparture{};
}

namespace
{
ActorLife NextLife(const CopyView& aView, SubjectId aId, const Resident* apPrevious)
{
    uint32_t life = apPrevious ? static_cast<uint32_t>(apPrevious->source.body.life) + 1 : 1;
    while (life && aView.retired.contains({aId, LifeId{life}}))
        ++life;
    return {aId, LifeId{life}};
}

bool SameLife(const Resident& aPrevious, const NpcObservation& aSeen)
{
    if (aPrevious.source.handle && aPrevious.source.handle != aSeen.handle)
        return false;
    if (!aSeen.actor)
        return true;
    const auto& before = aPrevious.report.state;
    const auto& now = aSeen.actor->state;
    return !aSeen.revived && !aPrevious.pendingRevival && (now.dead || (!before.dead && before.raised == now.raised));
}
} // namespace

Census ComparePopulation(const CopyView& aView, const std::map<SubjectId, Resident>& aPrevious,
                         std::span<const NpcObservation> aSeen)
{
    Census result;
    for (const auto& seen : aSeen)
    {
        const auto id = NpcSubject(seen.form);
        if (id == SubjectId{} || !seen.handle || result.present.contains(id))
            continue;
        const auto it = aPrevious.find(id);
        const auto* before = it == aPrevious.end() ? nullptr : &it->second;
        const bool keep = before && SameLife(*before, seen);
        if (!keep && !seen.actor)
            continue;
        const auto body = keep ? before->source.body : NextLife(aView, id, before);
        if (body.life == LifeId{})
            continue;
        auto report = seen.actor ? *seen.actor : before->report;
        report.body = body;
        if (!keep || before->report != report)
            result.changed.push_back(report);
        const ActorSource source{body, seen.form, seen.handle, {}, seen.fighting};
        const bool pending = !seen.actor && (seen.revived || (before && before->pendingRevival));
        result.present.emplace(id, Resident{source, std::move(report), seen.teammate, pending});
    }
    for (const auto& [id, previous] : aPrevious)
    {
        const auto current = result.present.find(id);
        if (current == result.present.end() || current->second.source.body != previous.source.body)
            result.retired.push_back(previous.source.body);
    }
    return result;
}
} // namespace Coop
