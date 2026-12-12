#include <algorithm>
#include <join/rules/Arrival.h>
#include <join/rules/Restore.h>
#include <set>

namespace Coop
{
namespace
{
const Character* SavedCharacter(const WorldSave& aSave, CharacterId aId)
{
    const auto it = std::ranges::find(aSave.characters, aId, &Character::id);
    return it == aSave.characters.end() ? nullptr : &*it;
}
} // namespace

std::optional<CharacterRoster> ResolveRoster(const WorldSave& aSave, const CharacterRoster& aPlaying)
{
    // Resolve everyone before allowing a native load to revert the current world.
    std::set<SubjectId> used;
    for (const auto& actor : aSave.actors)
        if (!actor.player)
            used.insert(actor.actor.body.actor);

    CharacterRoster roster;
    for (const auto& [player, current] : aPlaying)
    {
        auto selected = ResolveCharacter(current, SavedCharacter(aSave, current.id), aSave.story, aSave.rewards,
                                         CharacterSource::Carried);
        if (!selected || !used.insert(selected->body.actor).second)
            return {};
        roster.emplace(player, std::move(*selected));
    }
    return roster;
}

RestoredBody PlaceOnLoad(const WorldSave& aSave, const Character& aSelected, const ActorRecord* apBefore,
                         const Character& aHost)
{
    RestoredBody result;
    const auto body = aSelected.body;
    const bool saved = SavedCharacter(aSave, aSelected.id) != nullptr;
    for (const auto& track : aSave.motion)
        if (track.latest.body == (saved ? body : aHost.body))
        {
            result.position = track;
            result.position->latest.body = body;
            break;
        }
    if (!saved)
    {
        // A carried character arrives beside the host. A matching old form may belong to somebody else.
        if (apBefore && apBefore->actor.body == body)
            result.appearance = apBefore->actor;
        return result;
    }
    for (const auto& actor : aSave.actors)
        if (actor.player && actor.actor.body == body)
            result.appearance = actor.actor;
    for (const auto& point : aSave.graphs)
        if (point.next.stream.body == body)
            result.graph = point;
    return result;
}
} // namespace Coop
