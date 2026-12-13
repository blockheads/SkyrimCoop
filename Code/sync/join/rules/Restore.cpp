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
const Character* SavedCharacter(const WorldSave& aSave, CharacterId aId)
{
    const auto it = std::ranges::find(aSave.characters, aId, &Character::id);
    return it == aSave.characters.end() ? nullptr : &*it;
}

bool ApplyHeldDrop(SavedInventory& aInventory, const Pose& aPose)
{
    const auto item = std::ranges::find(aInventory.objects, aPose.object, &LooseItem::object);
    if (item == aInventory.objects.end() || !item->present || !item->drop || item->drop->image ||
        !aPose.WellFormed() || item->pose == aPose)
        return false;
    item->pose = aPose;
    return true;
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

bool HasActorTimers(const CharacterSheet& aSheet)
{
    return !aSheet.personal.effects.empty() || !aSheet.personal.cooldowns.empty();
}

std::optional<PoolDamage> GuestDamage(PlayerId aOwner, ActorLife aBody, const ActorRecord* apActor)
{
    if (!apActor || !apActor->player || apActor->owner != aOwner || apActor->actor.body != aBody)
        return {};
    const auto& state = apActor->actor.state;
    if (state.dead || state.health.current <= 0)
        return {};
    // RestoreCondition applies DAMAGE after equipment and spells have restored the temporary modifiers.
    PoolDamage damage{};
    size_t index = 0;
    for (const auto& pool : {state.health, state.magicka, state.stamina})
    {
        const float maximum = pool.permanent + pool.temporary;
        const float delta = pool.current - maximum;
        if (maximum <= 0 || pool.current < 0 || !Personal::ValidDamage(delta))
            return {};
        damage[index++] = delta;
    }
    return damage;
}

bool AdvanceActorTimers(Character& aCharacter, float aPlayedSeconds)
{
    if (!aCharacter.sheet || !HasActorTimers(*aCharacter.sheet) || !std::isfinite(aPlayedSeconds) || aPlayedSeconds <= 0)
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
        if (row->heldDrop && ApplyHeldDrop(aSave.inventory, *row->heldDrop))
            applied = true;
        if (AdvanceActorTimers(saved, row->playedSeconds))
            applied = true;
        if (saved.alive && saved.sheet && row->damage && saved.sheet->personal.damage != *row->damage &&
            std::ranges::all_of(*row->damage, Personal::ValidDamage))
        {
            saved.sheet->personal.damage = *row->damage;
            applied = true;
        }
        if (row->place && ValidLocation(*row->place))
        {
            saved.position = row->place;
            applied = true;
        }
    }
    return applied;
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
} // namespace Coop
