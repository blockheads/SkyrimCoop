#include <algorithm>
#include <fake/FakeSave.h>
#include <fake/Party.h>
#include <join/Images.h>
#include <join/OrdinaryImages.h>
#include <join/Installation.h>
#include <join/rules/Arrival.h>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Ordinary.h>
#include <join/rules/Personal.h>
#include <join/rules/Travelers.h>
#include <physics/BodyTypes.h>
#include <random>
#include <string_view>

namespace Coop::Tests
{
namespace
{
// Version 12, no screenshot, uncompressed. The fake inventory stands in for the native body.
using namespace std::string_view_literals;
constexpr auto kHeader = "TESV_SAVEGAME\x0e\0\0\0\x0c\0\0\0\0\0\0\0\0\0\0\0\0\0"sv;
} // namespace

void FakeSave::OpenHost(Game& aHost, CharacterId aId, const Bag& aBag)
{
    inventory.bag = aBag;
    inheritedSheet = Trained();
    inheritedSheet.name = "Ria";
    inheritedSheet.level = 27;
    if (aId == CharacterId{})
        aId = static_cast<CharacterId>(first.actor);
    REQUIRE(aHost.OpenHost({aId, first, aBag, static_cast<StoryId>(aHost.World()), 0, true, 101, inheritedSheet}, nullptr));
}

void FakeSave::Resume(Game& aHost, WorldId aNext, const NativeSave& aFiles)
{
    // A fixed slot overwritten without changing the timestamps. Exercise the host's
    // file stamp shortcut even when only another plugin's bytes changed.
    const auto stamp = [](const NativeSave& pair) {
        return PairStamp{{1, 50, 2, 3, static_cast<uint32_t>(pair.game.size())},
                         {1, 51, 2, 3, static_cast<uint32_t>(pair.coSave.size())}};
    };
    OrdinaryImages known;
    const auto previous = ShareWorld(loaded);
    if (const auto old = OrdinaryRecords(loaded.coSave); previous && old)
        known.Remember(stamp(loaded), SaveTransfer::Digest(*old), previous);
    ++ordinaryLoads;
    loaded = aFiles;
    REQUIRE(CompleteGame(loaded.game));
    constexpr auto file = "Save1.ess";
    REQUIRE(BeginLoad(file, true).ordinary == LoadResult::Reverting);
    const auto update = FinishLoad(file);
    REQUIRE(update.ordinary == LoadResult::Loaded);
    REQUIRE_FALSE(update.transfer);

    // Use the loaded player's native bag and sheet. Only the identity and story come from the co-save.
    const auto records = observations.Archive().Open();
    REQUIRE(records);
    const auto owner = DecideTraveler(TravelerUse::Host, 101, &*records);
    REQUIRE(owner);
    const auto player = ReadCharacter(*this);
    REQUIRE(player.sheet);
    const auto bag = inventory.ReadStacks({});
    REQUIRE(bag);
    const Character local{owner->id, first, *bag, owner->story, 0, true, 101, player.sheet};
    justLoaded = known.Known(stamp(loaded)) ? known.Match(stamp(loaded), observations.Archive().Current().get())
                                            : ShareWorld(loaded);
    REQUIRE(justLoaded);
    REQUIRE(aHost.ResumeHost(aNext, local, &*records));
    justLoaded.reset();
}

void FakeSave::ObservePlaced(Game& aHost, SubjectId aObject)
{
    LooseItem object{aObject, inventory.stacks.at(aObject).item, inventory.objects.at(aObject)};
    if (const auto pose = inventory.Position(aObject))
    {
        object.pose = *pose;
        object.pose.action = {};
        object.pose.tick = 0;
    }
    aHost.HostItems()->Place(object);
}

PendingImage FakeSave::UnpackWorld(SaveTransfer::Stream aStream, SharedImage aBase)
{
    if (decoding)
        return {};
    std::promise<DecodedWorld> ready;
    auto result = ready.get_future().share();
    if (delayDecode)
        decoding.emplace(std::move(ready));
    else
        ready.set_value(OpenWorld(aStream, aBase));
    return result;
}

bool FakeSave::Write(const std::optional<WorldSave>& aPoint)
{
    if (!aPoint || !CanSave())
        return false;
    const auto bytes = WriteRecords(*aPoint);
    return Save(aPoint->key, bytes) && MatchesPickup(aPoint->key, {key, saved}, bytes);
}

bool FakeSave::Save(SaveKey aKey, const std::string& aRecords)
{
    ++saves;
    key = aKey;
    if (refuse)
        return false;
    Wire::Buffer bytes;
    Wire::Buffer::Writer writer(&bytes);
    std::vector<BodySample> corpses;
    if (bodies)
        for (const auto& [id, read] : bodies->reads)
            if (read.sample.phase == BodyPhase::Dead)
                corpses.push_back({id, {}, 0, BodyPhase::Dead, read.sample.root, read.sample.parts});
    const auto place = playerPlace ? *playerPlace : std::nullopt;
    Wire::WriteArchive{writer}(Wire::List(inventory.bag, 65536), Wire::List(inventory.objects, 65536),
                               Wire::List(inventory.stacks, 65536), Wire::List(inventory.holders, 65536),
                               Wire::List(inventory.bound, 65536), Wire::List(inventory.positions, 65536),
                               place, sheet ? *sheet : inheritedSheet, Wire::List(corpses, 65536));
    if (motions)
        Wire::WriteArchive{writer}(Wire::List(*motions, 65536));
    // SKSE 2.3.1 header and a second plugin's record. A bare WRLD cannot be loaded as a co-save.
    static constexpr char base[] = "SKSE\x01\0\0\0\x10\0\x03\x02\x80\x06\x07\x01\x01\0\0\0"
                                   "TEST\x01\0\0\0\x18\0\0\0"
                                   "DATA\x01\0\0\0\x0c\0\0\0"
                                   "other plugin";
    auto container = ProjectCoSave(std::string_view(base, sizeof(base) - 1), aRecords);
    if (!container)
        return false;
    saved = {std::string(kHeader) + bytes.ToString(writer.Size()), std::move(*container)};
    // Opaque game data large enough to need several real compressed pieces.
    std::mt19937 random(static_cast<std::mt19937::result_type>(aKey.action));
    for (int i = 0; i < 110000; ++i)
        saved.game.push_back(static_cast<char>(random() & 255U));
    if (onSave)
        onSave();
    return true;
}

LoadResult FakeSave::Load(SaveKey aKey, const NativeSave& aFiles)
{
    ++loads;
    key = aKey;
    const auto submitted = observations.Load(aKey, aFiles, 0, [this](const NativeSave& aPair) {
        loaded = aPair;
        return result == LoadResult::Refused ? std::string_view{} : kStem;
    });
    if (submitted != LoadResult::Pending || result == LoadResult::Pending || aKey == SaveKey{})
        return submitted;
    if (result == LoadResult::Failed)
    {
        const auto failed = observations.Pump(
            {{LoadEvent::Started, std::string(kFile)}, {LoadEvent::Preparing}, {LoadEvent::Finished, {}, false}},
            {.attached = true});
        return failed.transfer.value().result;
    }
    return FinishLoad().transfer.value().result;
}

std::optional<ShoutLists> FakeSave::SetBase(const CharacterSheet& aSheet)
{
    calls.emplace_back("base");
    sheet = inheritedSheet;
    sheet->base = aSheet.base;
    sheet->level = aSheet.level;
    sheet->name = aSheet.name;
    sheet->weight = aSheet.weight;
    sheet->tints = aSheet.tints;
    return shouts;
}

bool FakeSave::SetSkills(const CharacterSheet& aSheet)
{
    calls.emplace_back("skills");
    sheet->experience = aSheet.experience;
    sheet->threshold = aSheet.threshold;
    sheet->skills = aSheet.skills;
    sheet->values = aSheet.values;
    sheet->permanent = aSheet.permanent;
    sheet->perkPoints = aSheet.perkPoints;
    return true;
}

bool FakeSave::AddShouts(std::span<const uint32_t> aShouts)
{
    calls.emplace_back("shouts");
    added.assign(aShouts.begin(), aShouts.end());
    return true;
}

bool FakeSave::Learned(CharacterSheet& aCurrent)
{
    calls.emplace_back("learned");
    aCurrent.perks = sheet->perks;
    aCurrent.spells = sheet->spells;
    aCurrent.words = sheet->words;
    return true;
}

bool FakeSave::SetLearned(const TalentChanges& aChanges)
{
    calls.emplace_back("talents");
    talents = aChanges;
    if (!deferPerkRemoval)
        for (const auto id : talents.removePerks)
            sheet->perks.erase(id);
    for (const auto& [id, rank] : talents.setPerks)
        sheet->perks[id] = rank;
    for (const auto id : talents.removeSpells)
        std::erase(sheet->spells, id);
    for (const auto id : talents.addSpells)
        sheet->spells.push_back(id);
    for (const auto id : talents.lockWords)
        std::erase(sheet->words, id);
    for (const auto id : talents.unlockWords)
        sheet->words.push_back(id);
    return true;
}

bool FakeSave::Knowledge(CharacterSheet& aCurrent)
{
    calls.emplace_back("knowledge");
    const auto& player = sheet ? *sheet : inheritedSheet;
    aCurrent.ingredients = player.ingredients;
    aCurrent.books = player.books;
    aCurrent.enchantments = player.enchantments;
    return true;
}

bool FakeSave::SetKnowledge(const KnowledgeChanges& aChanges)
{
    calls.emplace_back("discoveries");
    discoveries = aChanges;
    for (const auto& [id, value] : discoveries.ingredients)
    {
        if (value == IngredientKnowledge{})
            sheet->ingredients.erase(id);
        else
            sheet->ingredients[id] = value;
    }
    for (const auto& [id, value] : discoveries.books)
    {
        if (value == BookKnowledge{})
            sheet->books.erase(id);
        else
            sheet->books[id] = value;
    }
    for (const auto id : discoveries.forgetEnchantments)
        std::erase(sheet->enchantments, id);
    for (const auto id : discoveries.learnEnchantments)
        sheet->enchantments.push_back(id);
    return true;
}

std::optional<PersonalState> FakeSave::ReadPersonal()
{
    auto seen = sheet ? sheet->personal : inheritedSheet.personal;
    // As in the engine, check the entire spell, including effects which have already ended.
    std::erase_if(seen.effects, [&](const TimedEffect& aEffect) {
        const auto it = archetypes.find(aEffect.spell);
        return it != archetypes.end() &&
               std::ranges::any_of(it->second, [](uint32_t aType) { return !Personal::CanCarry(aType, 1, 0); });
    });
    return seen;
}

std::array<uint32_t, 3> FakeSave::HeldMagic()
{
    calls.emplace_back("hands");
    const auto& own = sheet ? sheet->personal : inheritedSheet.personal;
    return {own.leftSpell, own.rightSpell, own.voice};
}

bool FakeSave::SelectMagic(const Personal::Selection& aSelection)
{
    calls.emplace_back("select");
    auto& own = sheet->personal;
    const std::array slots{&own.leftSpell, &own.rightSpell, &own.voice};
    *slots.at(aSelection.slot) = aSelection.form;
    selections.push_back(aSelection);
    return true;
}

bool FakeSave::Favorites(std::span<const Favorite> aItems)
{
    calls.emplace_back("favorites");
    favorites.assign(aItems.begin(), aItems.end());
    whenPersonal = inventory.bag;
    return true;
}

bool FakeSave::Globals(const PersonalState& aPersonal)
{
    inheritedSheet.personal.scripts = aPersonal.scripts;
    inheritedSheet.personal.counters = aPersonal.counters;
    calls.emplace_back("globals");
    return true;
}

bool FakeSave::Effects(const Personal::Restore& aPlan)
{
    calls.emplace_back("effects");
    casts = aPlan.casts;
    if (refusePersonal || (instant && !casts.empty()))
        return false;
    for (const auto spell : casts)
    {
        instant = spell;
        if (Personal::FinishCast(spell, instant))
            instant = 0;
    }
    return true;
}

std::optional<PersonalCondition> FakeSave::Condition()
{
    calls.emplace_back("condition");
    return afterEffects;
}

bool FakeSave::Finish(const PersonalState& aState, const Personal::Adjustments& aDeltas)
{
    calls.emplace_back("finish");
    auto& own = sheet->personal;
    own.favorites = favorites;
    own.scripts = inheritedSheet.personal.scripts;
    own.counters = inheritedSheet.personal.counters;
    own.globals = aState.globals;
    own.training = aState.training;
    own.cooldowns = aState.cooldowns;
    own.effects.clear();
    if (!missImmediateCast)
        for (const auto& effect : aState.effects)
            if (std::ranges::find(casts, effect.spell) != casts.end())
                own.effects.push_back(effect);
    for (size_t i = 0; i < own.damage.size(); ++i)
        own.damage[i] = afterEffects.damage[i] + aDeltas.damage[i];
    own.firstPerson = aDeltas.firstPerson.value_or(afterEffects.firstPerson);
    deltas = aDeltas;
    return true;
}

EquipmentRead FakeSave::Equipment()
{
    if (inventory.reader)
        return {EquipmentAccess::Busy};
    EquipmentRead result{EquipmentAccess::Observed, inventory.bag};
    for (const auto& [item, count] : inventory.bag)
        if (item.alias != SubjectId{} && !item.quest)
            result.aliases.emplace(item, count);
    return result;
}

EquipmentAccess FakeSave::Unequip(const Quantity& aWorn)
{
    calls.emplace_back("equipment");
    ++equipmentCalls;
    if (refuseEquipment)
        return EquipmentAccess::Issued;
    auto carried = aWorn.item;
    carried.worn = carried.wornLeft = carried.cannotWear = false;
    inventory.bag.erase(aWorn.item);
    inventory.bag[carried] += aWorn.count;
    return EquipmentAccess::Issued;
}

EquipmentAccess FakeSave::Supply(const Quantity& aCarried, const Quantity& aWorn)
{
    calls.emplace_back("equipment");
    ++equipmentCalls;
    if (!refuseEquipment)
        inventory.Adjust(aCarried.item, aCarried.count, aWorn.count - aCarried.count);
    return EquipmentAccess::Issued;
}

EquipmentAccess FakeSave::Equip(const Quantity& aCarried, const Quantity& aWorn)
{
    calls.emplace_back("equipment");
    ++equipmentCalls;
    if (refuseEquipment)
        return EquipmentAccess::Issued;
    auto& count = inventory.bag.at(aCarried.item);
    count -= aWorn.count;
    if (!count)
        inventory.bag.erase(aCarried.item);
    inventory.bag[aWorn.item] += aWorn.count;
    return EquipmentAccess::Issued;
}

LoadUpdate FakeSave::BeginLoad(std::string_view aFile, bool aAttached)
{
    prepared = true;
    return observations.Pump({{LoadEvent::Started, std::string(aFile)}, {LoadEvent::Preparing}, {LoadEvent::Revert}},
                             {.attached = aAttached});
}

LoadUpdate FakeSave::FinishLoad(std::string_view aFile, bool aAttached)
{
    if (!prepared)
        static_cast<void>(BeginLoad(aFile, aAttached));
    prepared = false;
    // 442580 finds neither field in a private stem and uses zero with the game's flag.
    if (observations.Transferring())
        identity = display = SaveIdentity{0, gameModded};
    Wire::Buffer::Reader reader(std::string_view(loaded.game).substr(kHeader.size()));
    inventory.bag.clear();
    inventory.objects.clear();
    inventory.stacks.clear();
    inventory.bound.clear();
    inventory.holders.clear();
    inventory.marked.clear();
    inventory.held.reset();
    inventory.positions.clear();
    inventory.supported.clear();
    std::optional<Location> place;
    CharacterSheet local;
    std::vector<BodySample> corpses;
    // A Skyrim load replaces models. The adapter still owns the old registrations until cleared.
    actors.localModels.clear();
    actors.hidden.clear();
    Wire::ReadArchive{reader}(Wire::List(inventory.bag, 65536), Wire::List(inventory.objects, 65536),
                              Wire::List(inventory.stacks, 65536), Wire::List(inventory.holders, 65536),
                              Wire::List(inventory.bound, 65536), Wire::List(inventory.positions, 65536),
                              place, local, Wire::List(corpses, 65536));
    if (bodies)
    {
        // New Havok models keep the native pose, never the old springs, driver or timing.
        std::erase_if(bodies->reads, [](const auto& row) { return row.second.sample.phase == BodyPhase::Dead; });
        for (auto& corpse : corpses)
        {
            const auto id = corpse.id;
            bodies->reads[id] = {std::move(corpse), 1};
        }
    }
    if (playerPlace)
        *playerPlace = place;
    if (!observations.Transferring())
        sheet = std::move(local);
    if (motions)
    {
        motions->clear();
        Wire::ReadArchive{reader}(Wire::List(*motions, 65536));
    }
    inherited = inventory.bag;

    // 442580 reports the extension even for a load submitted by stem.
    WorldRecord record;
    if (const auto bytes = ReadCoSave(loaded.coSave))
        record.bytes = std::make_shared<const std::string>(*bytes);
    return observations.Pump({{.kind = LoadEvent::Records, .record = std::move(record)},
                              {LoadEvent::World},
                              {LoadEvent::Finished, {}, true}},
                             {.ready = true, .attached = aAttached});
}
} // namespace Coop::Tests
