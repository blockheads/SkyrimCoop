#include <algorithm>
#include <cmath>
#include <core/rules/Location.h>
#include <join/rules/Arrival.h>
#include <join/rules/Equipment.h>
#include <join/rules/Personal.h>
#include <join/rules/Restore.h>
#include <set>
#include <utility>

namespace Coop
{
namespace
{
template <class T> auto* SavedCharacter(T& aSave, CharacterId aId)
{
    const auto it = std::ranges::find(aSave.characters, aId, &Character::id);
    return it == aSave.characters.end() ? nullptr : &*it;
}

std::optional<Character> ReloadCharacter(PlayerId aPlayer, const Character& aCurrent, const Character* apSaved,
                                         StoryId aStory, std::span<const Gift> aRewards, ReloadContext aContext)
{
    const bool firstEntry = aContext.waiting && aContext.waiting->contains(aPlayer);
    const auto source = firstEntry && !apSaved ? CharacterSource::Joining : CharacterSource::Carried;
    auto selected = ResolveCharacter(aCurrent, apSaved, aStory, aRewards, source);
    if (!selected)
        return {};
    if (firstEntry)
        selected->position.reset();
    if (aContext.wiped && !selected->alive)
    {
        selected->alive = true;
        if (selected->sheet)
        {
            selected->sheet->personal.damage[0] = 0;
            selected->sheet->personal.effects.clear();
        }
    }
    return selected;
}
} // namespace

bool AtSavedPosition(const Location& aSeen, const Location& aTarget)
{
    // Queued player travel lifts the target and settles it on the floor (40744).
    return aSeen.cell == aTarget.cell && std::hypot(aSeen.x - aTarget.x, aSeen.y - aTarget.y) < 1.f &&
           std::abs(aSeen.z - aTarget.z) <= 32.f;
}

bool HasActorTimers(const std::optional<CharacterSheet>& aSheet)
{
    return aSheet && (!aSheet->personal.effects.empty() || !aSheet->personal.cooldowns.empty());
}

bool AdvanceActorTimers(Character& aCharacter, float aPlayedSeconds)
{
    if (!HasActorTimers(aCharacter.sheet) || !std::isfinite(aPlayedSeconds) || aPlayedSeconds <= 0)
        return false;
    auto& state = aCharacter.sheet->personal;
    state = Personal::Advance(std::move(state), aPlayedSeconds);
    return true;
}

bool ApplyGuestSamples(WorldSave& aSave, const GuestSamples& aSamples)
{
    bool applied = false;
    for (auto& saved : aSave.characters)
    {
        if (saved.id == aSave.player)
            continue;
        const auto row = std::ranges::find_if(aSamples, [&](const GuestSample& sample) {
            return sample.id == saved.id && sample.account == saved.account && sample.body == saved.body;
        });
        if (row == aSamples.end())
            continue;
        if (AdvanceActorTimers(saved, row->playedSeconds))
            applied = true;
        if (row->place && ValidLocation(*row->place))
        {
            saved.position = row->place;
            applied = true;
        }
    }
    return applied;
}

std::optional<CharacterRoster> ResolveRoster(const WorldSave& aSave, const CharacterRoster& aPlaying,
                                             ReloadContext aContext)
{
    // Resolve everyone before allowing a native load to revert the current world.
    std::set<SubjectId> used;
    for (const auto& actor : aSave.actors)
        if (!actor.player)
            used.insert(actor.actor.body.actor);

    auto connected = used;
    CharacterRoster roster;
    for (const auto& [player, current] : aPlaying)
    {
        const auto* saved = SavedCharacter(aSave, current.id);
        auto selected = ReloadCharacter(player, current, saved, aSave.story, aSave.rewards, aContext);
        // Only compare seats within the same roster. An absent guest may occupy a saved guest's old seat.
        if (!selected || (saved && !used.insert(saved->body.actor).second))
            return {};
        if (current.id != aSave.player)
            selected->body = current.body;
        if (!connected.insert(selected->body.actor).second)
            return {};
        roster.emplace(player, std::move(*selected));
    }
    return roster;
}

std::optional<CharacterRoster> FollowHost(const WorldSave* apRecords, const Character& aLocal,
                                          const CharacterRoster& aGuests, StoryId aFallback, ReloadContext aContext)
{
    if (!ValidCharacter(aLocal) || !aLocal.account || aFallback == StoryId{})
        return {};
    if (apRecords && (!ValidSave(*apRecords) || (apRecords->player != CharacterId{} && apRecords->player != aLocal.id)))
        return {};
    const auto story = apRecords ? apRecords->story : aFallback;
    const auto rewards = apRecords ? std::span<const Gift>(apRecords->rewards) : std::span<const Gift>{};
    CharacterRoster roster;
    std::set<SubjectId> used{aLocal.body.actor};
    for (const auto& [player, current] : aGuests)
    {
        if (current.id == aLocal.id || !used.insert(current.body.actor).second)
            continue;
        const auto* saved = apRecords ? SavedCharacter(*apRecords, current.id) : nullptr;
        auto selected = ReloadCharacter(player, current, saved, story, rewards, aContext);
        if (!selected)
            continue;
        if (!saved)
        {
            // Once retained, this guest's outfit belongs to the loaded world, even before the first capture.
            auto bag = ArrivalBag(std::move(selected->bag), aLocal.bag, false);
            if (!bag)
                continue;
            selected->bag = std::move(*bag);
        }
        selected->body = current.body;
        roster.emplace(player, std::move(*selected));
    }
    return roster;
}

RestoredBody PlaceOnLoad(const WorldSave& aSave, const Character& aSelected, const ActorRecord* apBefore,
                         const Character& aHost)
{
    RestoredBody result;
    const auto body = aSelected.body;
    const auto* saved = SavedCharacter(aSave, aSelected.id);
    if (saved && saved->account != aSelected.account)
        return {};
    // A seat can belong to another character in the loaded world. Only the host owns the ESS position.
    if (saved && aSelected.position && aSelected.position == saved->position && aSelected.id != aHost.id)
        result.position = MotionState{ActorSample{body, {}, 0, *saved->position}};
    else
    {
        const auto host = std::ranges::find_if(aSave.motion, [&](const MotionState& aTrack) {
            return aTrack.latest.body == aHost.body;
        });
        if (host != aSave.motion.end())
        {
            result.position = *host;
            result.position->latest.body = body;
        }
    }
    if (!saved || saved->body != body || std::ranges::count(aSave.characters, body, &Character::body) != 1)
    {
        if (apBefore && apBefore->actor.body == body && apBefore->actor.state.dead != aSelected.alive)
            result.appearance = apBefore->actor;
        return result;
    }
    if (aSelected.alive != saved->alive)
        return result; // No corpse or death graph from before a wipe.
    for (const auto& actor : aSave.actors)
        if (actor.player && actor.actor.body == body)
            result.appearance = actor.actor;
    for (const auto& point : aSave.graphs)
        if (point.next.stream.body == body)
            result.graph = point;
    return result;
}
} // namespace Coop
