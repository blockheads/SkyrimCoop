#include <party/rules/Stacks.h>
#include <algorithm>
#include <core/rules/Body.h>
#include <core/rules/Location.h>
#include <Values/Holdings.h>
#include <join/rules/Arrival.h>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Sheet.h>
#include <join/rules/Talents.h>
#include <party/rules/Rewards.h>
#include <set>

namespace Coop
{
bool ValidCharacter(const Character& aCharacter)
{
    return (!aCharacter.position || ValidLocation(*aCharacter.position)) &&
           aCharacter.sheet.has_value() == (aCharacter.account != 0) &&
           (!aCharacter.sheet || ValidSheet(*aCharacter.sheet)) && aCharacter.id != CharacterId{} &&
           aCharacter.body.actor != SubjectId{} && aCharacter.body.life != LifeId{} &&
           std::ranges::all_of(aCharacter.bag,
                               [](const auto& aRow) { return aRow.first.WellFormed() && aRow.second >= 0; });
}

std::optional<Character> ResolveCharacter(const Character& aCurrent, const Character* apSaved, StoryId aWorld,
                                          std::span<const Gift> aRewards, CharacterSource aSource)
{
    if (!ValidCharacter(aCurrent) || (apSaved && (apSaved->id != aCurrent.id || apSaved->account != aCurrent.account)))
        return {};
    const bool carried = aSource == CharacterSource::Carried;
    const bool useSaved = apSaved && (carried || aCurrent.lastWorld == aWorld);
    Character selected = useSaved ? *apSaved : aCurrent;
    if (!carried)
    {
        selected.body = aCurrent.body;
        // Strip foreign bindings before counting missing keys. A returning outfit is resolved against
        // this world's actual lists by ArrivalBag at capture.
        if (!useSaved)
            std::erase_if(selected.bag, [](const auto& aRow) { return aRow.first.HasBinding(); });
    }
    if (!carried || !apSaved)
        selected.position.reset();
    // Reward progress belongs to the destination's record, never to the imported bag.
    selected.receivedThrough = apSaved ? apSaved->receivedThrough : (carried ? aRewards.size() : 0);
    selected.lastWorld = aWorld;
    if (selected.receivedThrough > aRewards.size() || !ValidCharacter(selected))
        return {};
    // Only the installed character can compute progression. Check the rest for overflow now,
    // but do not credit items beyond that point until the owning game confirms the earlier award.
    std::optional<Bag> projected;
    for (auto i = selected.receivedThrough; i < aRewards.size(); ++i)
    {
        const auto& gift = aRewards[i];
        if (gift.change)
        {
            if (!ValidGift(gift))
                return {};
            if (!projected)
                projected = selected.bag;
            continue;
        }
        auto& bag = projected ? *projected : selected.bag;
        const auto count = RewardBalance(bag, gift);
        const auto next = RewardCount(count, gift);
        if (!next)
            return {};
        if (*next != count)
            bag[StackKey{gift.item}] = *next;
        if (!projected)
            ++selected.receivedThrough;
    }
    return selected;
}

void RetainKeys(Bag& aBag, const Bag* apSaved, std::span<const Gift> aReceived, std::set<ItemId> aKeys)
{
    // The destination, not a name or a claimed story id, establishes which keys belong here.
    // An earned key can be a different stack variant. Bindings are resolved separately by ArrivalBag.
    if (apSaved)
        for (const auto& [item, count] : *apSaved)
            if (count && !item.HasBinding())
                aKeys.erase(item.base);
    if (aKeys.empty())
        return;
    for (const auto& gift : aReceived)
        if (gift.key)
            aKeys.erase(gift.item);
    std::erase_if(aBag, [&](const auto& aRow) { return aKeys.contains(aRow.first.base); });
}

bool Expired(uint64_t aRequested, uint64_t aNow)
{
    return aNow >= aRequested && aNow - aRequested >= 180000;
}

SaveStep DecideSave(SaveBoundary aBoundary, uint64_t aRequested, uint64_t aNow)
{
    if (Expired(aRequested, aNow))
        return SaveStep::Expire;
    if (aBoundary.unrecordedInventory || aBoundary.nativeChanges || !aBoundary.available)
        return SaveStep::Wait;
    return SaveStep::Capture;
}

LoadStep ResolveLoad(LoadResult aPhase, LoadResult aReport)
{
    if (aPhase != LoadResult::Requested && aPhase != LoadResult::Pending && aPhase != LoadResult::Reverting)
        return LoadStep::Ignore;
    switch (aReport)
    {
    case LoadResult::Pending:
        return aPhase == LoadResult::Reverting ? LoadStep::Ignore : LoadStep::Wait;
    case LoadResult::Reverting:
        return LoadStep::Wait;
    case LoadResult::Refused:
        return aPhase == LoadResult::Reverting ? LoadStep::Stop : LoadStep::Resume;
    case LoadResult::Failed:
        return LoadStep::Stop;
    case LoadResult::Loaded:
        return LoadStep::Replace;
    case LoadResult::Playing:
    case LoadResult::Requested:
        return LoadStep::Ignore;
    }
    return LoadStep::Ignore;
}

namespace
{
bool ValidInventory(const SavedInventory& aInventory)
{
    std::set<SubjectId> objects;
    std::set<uint32_t> images;
    for (const auto& item : aInventory.objects)
    {
        if (item.object == SubjectId{} || !item.item.WellFormed() || !item.pose.WellFormed() || item.count <= 0 ||
            !objects.insert(item.object).second)
            return false;
        if (item.drop)
        {
            const auto& drop = *item.drop;
            if (!drop.site.WellFormed() || item.object < SubjectId{0xff00000000000000ULL} ||
                !ValidDrop(Quantity{item.item, item.count}) ||
                (item.present && item.item.HasBinding() && !drop.image) || drop.player != PlayerId{} || drop.change ||
                (drop.image && (!item.present || drop.image < 0xff000000 || !images.insert(drop.image).second)))
                return false;
        }
    }
    std::set<SubjectId> stacks;
    for (const auto& list : aInventory.legacyAliases)
        if (!stacks.insert(list.stack).second)
            return false;

    // Older v23 records repeated the merchant's till on each stock entry.
    std::set<std::pair<SubjectId, ItemId>> listings;
    std::map<SubjectId, int32_t> tills;
    for (const auto& offer : aInventory.legacyStock)
    {
        if (offer.count < 0 || offer.till < 0 || !listings.emplace(offer.merchant, offer.item).second)
            return false;
        const auto [it, inserted] = tills.emplace(offer.merchant, offer.till);
        if (!inserted && it->second != offer.till)
            return false;
    }
    return true;
}
} // namespace

bool ValidSave(const WorldSave& aSave)
{
    if (aSave.version != WorldSave::kVersion || aSave.story == StoryId{} || aSave.key.world == WorldId{} ||
        aSave.key.action == ActionId{})
        return false;
    if (!ValidInventory(aSave.inventory) || aSave.bodies.size() > 65536)
        return false;
    std::set<BodyId> bodies;
    for (const auto& sample : aSave.bodies)
        if (!ValidBody(sample) || (sample.phase != BodyPhase::Loose && sample.phase != BodyPhase::Dead) ||
            !bodies.insert(sample.id).second)
            return false;
    std::set<CharacterId> ids;
    for (const auto& character : aSave.characters)
        if (!ValidCharacter(character) || character.receivedThrough > aSave.rewards.size() ||
            !ids.insert(character.id).second)
            return false;
    if (aSave.followers.size() > 65536 || aSave.horses.size() > 65536)
        return false;
    // Claims are optional. Restore ignores a character no longer present in the party.
    const auto valid = [](const SavedCompanion& aEntry) {
        return aEntry.form && aEntry.form != 0x14 && aEntry.base && aEntry.character != CharacterId{};
    };
    std::set<uint32_t> followers;
    for (const auto& follower : aSave.followers)
        if (!valid(follower) || (ids.contains(follower.character) && !followers.insert(follower.form).second))
            return false;
    std::set<CharacterId> riders;
    for (const auto& horse : aSave.horses)
        if (!valid(horse) || (ids.contains(horse.character) && !riders.insert(horse.character).second))
            return false;
    if (aSave.player != CharacterId{} && !ids.contains(aSave.player))
        return false;
    return std::ranges::all_of(aSave.rewards, ValidGift);
}

WorldSave ForGuest(const WorldSave& aWorld, const Character& aCharacter, SaveKey aKey)
{
    WorldSave result;
    result.key = aKey;
    result.story = aWorld.story;
    result.player = aCharacter.id;
    result.characters.push_back(aCharacter);
    result.characters.back().receivedThrough = 0;
    result.inventory.objects = aWorld.inventory.objects;
    result.actors = aWorld.actors;
    // Motion and graph points come from their current writers when the image has loaded.
    return result;
}

bool MatchesGuest(const WorldSave& aSave, SaveKey aKey, ActorLife aBody, const std::optional<GuestChoice>& aChoice)
{
    if (aSave.key != aKey || aSave.characters.size() != 1 || !aSave.rewards.empty())
        return false;
    const auto& player = aSave.characters.front();
    if (aSave.player != player.id || player.body != aBody || player.lastWorld != aSave.story)
        return false;
    // Direct games can already have a seat. Every network admission pins a local choice.
    if (!aChoice)
        return true;
    const auto& pick = *aChoice;
    if (!pick.account || player.account != pick.account || player.id != pick.shown.id || !player.sheet ||
        !CanApplyTalents(*player.sheet))
        return false;
    // A rewind (including the first load after a wipe) replaces the story and the displayed sheet.
    return aKey.world != pick.world || (aSave.story == pick.story && player.sheet->name == pick.shown.name &&
                                        player.sheet->level == pick.shown.level);
}

bool MatchesPickup(SaveKey aKey, const FilePickup& aFiles, const std::string& aSection)
{
    return aKey == aFiles.key && aFiles.files && !aFiles.files->game.empty() &&
           ReadCoSave(aFiles.files->coSave) == aSection;
}

EntryStep DecideEntry(WorldId aWorld, const EntryStatus& aCurrent, const EntryStatus& aNotice)
{
    if (aNotice.key.world != aWorld || aNotice.key.action == ActionId{} ||
        (aCurrent.key.action != ActionId{} && aCurrent.key != aNotice.key))
        return EntryStep::Ignore;

    switch (aCurrent.phase)
    {
    case EntryPhase::Waiting:
        if (aNotice.phase == EntryPhase::Waiting ||
            (aNotice.phase == EntryPhase::Transfer && aNotice.digest.size() == 32))
            return EntryStep::Advance;
        break;
    case EntryPhase::Transfer:
        break;
    case EntryPhase::Installed:
        if (aNotice.phase == EntryPhase::Ready && aNotice.digest == aCurrent.digest)
            return EntryStep::Advance;
        break;
    default:
        return EntryStep::Ignore;
    }
    if (aNotice.phase == EntryPhase::Failed || aNotice.phase == EntryPhase::Refused ||
        aNotice.phase == EntryPhase::TimedOut)
        return EntryStep::Discard;
    return EntryStep::Ignore;
}

bool InstallingEntry(EntryPhase aPhase, LoadResult aLoad) noexcept
{
    return aPhase == EntryPhase::Transfer && (aLoad == LoadResult::Reverting || aLoad == LoadResult::Loaded);
}

bool ReportLoading(EntryPhase aPhase, LoadResult aLoad, std::optional<uint64_t> aLast, uint64_t aNow) noexcept
{
    if (!InstallingEntry(aPhase, aLoad))
        return false;
    // Report preparation and completion immediately. Only the native wait can outlast the install budget.
    constexpr uint64_t kReportMs = 30000;
    return !aLast || (aLoad == LoadResult::Reverting && aNow >= *aLast && aNow - *aLast >= kReportMs);
}

ReplyDecision DecideReply(const EntryStatus& aStatus, VisitPath aPath, size_t aSent, size_t aSize, bool aHasBase,
                          const EntryStatus& aReply)
{
    if (aPath == VisitPath::AwaitingWorld && aReply.phase == EntryPhase::Waiting &&
        aReply.key == SaveKey{aStatus.key.world, {}})
    {
        if (aStatus.phase != EntryPhase::Waiting)
            return {ReplyStep::BeginTransfer, aStatus.phase};
        return {ReplyStep::BeginTransfer};
    }
    if (aReply.key != aStatus.key)
        return {ReplyStep::Ignore};
    if (aReply.phase == EntryPhase::Failed || aReply.phase == EntryPhase::Refused)
        return {ReplyStep::Reject, aReply.phase};
    if (aPath == VisitPath::AwaitingWorld || aSize == 0 || aSent != aSize || aStatus.phase != EntryPhase::Transfer ||
        aStatus.digest.size() != 32 || aStatus.digest != aReply.digest)
        return {ReplyStep::Ignore};
    if (aReply.phase == EntryPhase::MissingBase)
        return {aHasBase ? ReplyStep::RetryFull : ReplyStep::Ignore};
    if (aReply.phase == EntryPhase::Transfer)
        return {ReplyStep::Loading};
    if (aReply.phase == EntryPhase::Installed)
        return {ReplyStep::Admit};
    return {ReplyStep::Ignore};
}
} // namespace Coop
