#include <algorithm>
#include <cmath>
#include <tools/rules/Chat.h>
#include <tools/rules/Roster.h>

namespace Coop
{
float PartyHealth(const ActorCondition& aState) noexcept
{
    if (aState.dead)
        return 0.f;
    const auto& pool = aState.health;
    const float maximum = pool.permanent + pool.temporary;
    if (!std::isfinite(maximum) || maximum <= 0.f || !std::isfinite(pool.current))
        return -1.f;
    return std::clamp(pool.current / maximum, 0.f, 1.f);
}

PartyProfile WithLife(PartyProfile aMember, ActorLife aBody, bool aAlive)
{
    if (aMember.body != aBody)
        aMember.health = -1.f;
    aMember.body = aBody;
    aMember.alive = aAlive;
    if (!aAlive)
        aMember.health = 0.f;
    return aMember;
}

PartyProfile WithSheet(PartyProfile aMember, PlayerId aPlayer, const CharacterSheet& aSheet)
{
    aMember.name = PartyName(aSheet.name, aPlayer, aMember.name);
    aMember.level = aSheet.level;
    return aMember;
}

PlayerId PlayerOf(const PartyProfiles& aMembers, ActorLife aBody)
{
    for (const auto& [id, member] : aMembers)
        if (member.body == aBody)
            return id;
    return {};
}

bool CanShowMember(const PartyProfile* apPrevious, const MemberChange& aChange)
{
    if (aChange.player == PlayerId{})
        return false;
    if (!aChange.profile)
        return !aChange.arrived && apPrevious;
    const auto& next = *aChange.profile;
    if (apPrevious && !apPrevious->alive && apPrevious->body == next.body && next.alive)
        return false;
    return next.body.actor != SubjectId{} && next.body.life != LifeId{} &&
           PartyName(next.name, aChange.player) == next.name &&
           (next.alive ? next.health == -1.f || (next.health >= 0 && next.health <= 1) : next.health == 0);
}

std::optional<PartyProfile> ObserveMember(const PartyProfile* apMember, const ActorRecord& aActor)
{
    const auto& actor = aActor.actor;
    if (!apMember || !aActor.player || actor.body != apMember->body || (!apMember->alive && !actor.state.dead))
        return {};
    // A death republishes the last actor, whose appearance can predate a sheet rename.
    if (actor.state.dead)
        return WithLife(*apMember, actor.body, false);
    auto next = *apMember;
    next.name = PartyName(actor.looks.name, aActor.owner, next.name);
    if (actor.state.level && actor.state.level <= UINT16_MAX)
        next.level = static_cast<uint16_t>(actor.state.level);
    next.health = PartyHealth(actor.state);
    return next;
}

PartyProfile DescribeMember(PlayerId aPlayer, ActorLife aBody, bool aAlive, const CharacterSheet* apSheet,
                            const ActorRecord* apActor)
{
    auto profile = WithLife({}, aBody, aAlive);
    profile.name = PartyName({}, aPlayer);
    if (apSheet)
        profile = WithSheet(profile, aPlayer, *apSheet);
    return SnapshotMember(profile, aAlive, apActor && apActor->owner == aPlayer ? apActor : nullptr);
}

PartyProfile SnapshotMember(PartyProfile aMember, bool aAlive, const ActorRecord* apActor)
{
    // The host can restore a saved actor directly, without an incoming report.
    if (apActor && apActor->player && apActor->actor.body == aMember.body)
    {
        const auto& actor = apActor->actor;
        if (!aMember.level)
        {
            aMember.name = PartyName(actor.looks.name, apActor->owner, aMember.name);
            if (actor.state.level <= UINT16_MAX)
                aMember.level = static_cast<uint16_t>(actor.state.level);
        }
        aMember.health = PartyHealth(actor.state);
    }
    return WithLife(aMember, aMember.body, aAlive);
}

std::optional<ChatLine> MemberNotice(const PartyProfile* apPrevious, const MemberChange& aChange, PlayerId aLocal,
                                     const PartyProfile* apKiller)
{
    if (!aChange.profile)
    {
        if (apPrevious && aChange.player != aLocal)
            return ChatLine{{}, {}, apPrevious->name + " left the party.", true};
        return {};
    }
    const auto& next = *aChange.profile;
    if (!apPrevious && aChange.arrived && aChange.player != aLocal)
        return ChatLine{{}, {}, next.name + " joined the party.", true};
    if (apPrevious && apPrevious->body == next.body && apPrevious->alive && !next.alive)
        return DescribeDeath(next, apKiller);
    return {};
}

std::vector<PartyRow> DescribeRoster(const PartyProfiles& aMembers, PlayerId aLocal, PlayerId aHost)
{
    std::vector<PartyRow> rows;
    rows.reserve(aMembers.size());
    for (const auto& [player, profile] : aMembers)
        if (player != aLocal)
            rows.push_back({player, profile.name, player == aHost, profile.level, profile.health});
    std::ranges::sort(rows, [](const PartyRow& aLeft, const PartyRow& aRight) {
        if (aLeft.host != aRight.host)
            return aLeft.host;
        if (aLeft.name != aRight.name)
            return aLeft.name < aRight.name;
        return aLeft.player < aRight.player;
    });
    return rows;
}
} // namespace Coop
