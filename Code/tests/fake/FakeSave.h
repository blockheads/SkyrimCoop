#pragma once
#include <Values/BodyMotion.h>
#include <fake/FakeCopies.h>
#include <fake/FakeInventory.h>
#include <join/CharacterPort.h>
#include <join/SaveObservations.h>
#include <join/SavePort.h>
#include <map>
#include <utility>

namespace Coop
{
class Game;
struct BodyScene;
} // namespace Coop

namespace Coop::Tests
{
inline CharacterSheet Trained()
{
    CharacterSheet sheet;
    sheet.name = "Traveler";
    sheet.base = "player base";
    for (uint8_t id = 6; id <= 23; ++id)
        sheet.values[id] = 15;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 0;
    return sheet;
}

struct FakeSave final : SavePort, CharacterPort, SaveCataloguePort
{
    FakeSave(FakeInventory& aBag, FakeCopies& aActors) : inventory(aBag), actors(aActors)
    {
    }
    FakeInventory& inventory;
    FakeCopies& actors;
    bool available{true};
    bool refuse{};
    LoadResult result{LoadResult::Loaded};
    int saves{}, loads{}, fades{};
    SaveKey key;

    SaveObservations observations;
    SaveIdentity identity, display;
    bool gameModded{true}, refuseSelection{};
    int identitySelections{};
    std::optional<SaveCatalogue> ReadCatalogue() const override
    {
        return SaveCatalogue{identity, gameModded};
    }
    bool SelectIdentity(SaveIdentity aExpected, SaveIdentity aIdentity) override
    {
        if (refuseSelection || identity != aExpected)
            return false;
        ++identitySelections;
        identity = display = aIdentity;
        return true;
    }
    [[nodiscard]] bool BackUp()
    {
        return CanSave() && observations.BackUp(*this, [this](const PartyArchive::Record& aRecord) {
            return Save({}, *aRecord) ? std::optional{saved} : std::nullopt;
        });
    }
    static constexpr std::string_view kStem = "SkyrimCoopa13f";
    static constexpr std::string_view kFile = "SkyrimCoopa13f.ess";
    NativeSave saved, loaded;
    // An ordinary host load is driven by Skyrim. Only guests submit private loads to SavePort.
    int ordinaryLoads{};
    std::optional<Location>* playerPlace{};
    LoadedWorldImage justLoaded;
    void OpenHost(Game& aHost, CharacterId aId = {}, const Bag& aBag = {});
    void Resume(Game& aHost, WorldId aNext, const NativeSave& aFiles);
    void ObservePlaced(Game& aHost, SubjectId aObject);
    [[nodiscard]] LoadedWorldImage LoadedWorld() override
    {
        return std::exchange(justLoaded, {});
    }
    // Detailed Havok state is in Skyrim's file. A script command only describes its current model.
    std::map<SubjectId, BodySetting>* motions{};
    BodyScene* bodies{};
    Bag inherited;
    std::function<void()> onSave;
    std::function<void()> onHostLoad;
    bool delayDecode{};
    std::optional<std::promise<DecodedWorld>> decoding;
    [[nodiscard]] PendingImage UnpackWorld(SaveTransfer::Stream aStream, SharedImage aBase) override;
    mutable uint32_t busyChecks{};
    [[nodiscard]] bool CanSave() const override
    {
        if (!available)
            ++busyChecks;
        return available;
    }
    [[nodiscard]] bool Save(SaveKey aKey, const std::string& aRecords) override;
    // In-process rewinds need the whole image that a real join captures, including the simulated world.
    [[nodiscard]] bool Write(const std::optional<WorldSave>& aPoint);
    [[nodiscard]] LoadResult Load(SaveKey aKey, const NativeSave& aFiles) override;
    bool refuseEquipment{}, refusePersonal{}, deferPerkRemoval{};
    int equipmentCalls{};
    std::vector<std::string> calls;
    CharacterSheet inheritedSheet;
    ShoutLists shouts;
    TalentChanges talents;
    std::map<uint32_t, std::string> talentNames;
    KnowledgeChanges discoveries;
    PersonalCondition afterEffects;
    Personal::Adjustments deltas;
    std::vector<Personal::Selection> selections;
    std::vector<uint32_t> added, casts;
    std::vector<Favorite> favorites;
    std::optional<CharacterSheet> sheet;
    Bag whenPersonal;
    CharacterPort& Player() override
    {
        return *this;
    }
    // A spell's effects as Skyrim's record lists them: archetype and duration.
    std::map<uint32_t, std::vector<std::pair<uint32_t, int32_t>>> archetypes;
    // Skyrim's form types by ID. A parsed base must name each with its type, as FormState::Load checks.
    std::map<uint32_t, uint8_t> forms;
    uint32_t instant{};
    bool missImmediateCast{};
    std::optional<PersonalState> ReadPersonal() override;
    std::optional<CharacterSheet> ReadTalents(CharacterSheet aSeen) override
    {
        auto current = sheet ? *sheet : inheritedSheet;
        current.personal = std::move(aSeen.personal);
        current.ingredients = std::move(aSeen.ingredients);
        current.books = std::move(aSeen.books);
        current.enchantments = std::move(aSeen.enchantments);
        return current;
    }
    std::optional<ShoutLists> SetBase(const CharacterSheet&) override;
    bool SetSkills(const CharacterSheet&) override;
    bool AddShouts(std::span<const uint32_t>) override;
    bool Learned(CharacterSheet&) override;
    std::string TalentName(uint32_t aForm) override
    {
        const auto found = talentNames.find(aForm);
        return found != talentNames.end() ? found->second : std::string{};
    }
    bool SetLearned(const TalentChanges&) override;
    bool Knowledge(CharacterSheet&) override;
    bool SetKnowledge(const KnowledgeChanges&) override;
    std::array<uint32_t, 3> HeldMagic() override;
    bool SelectMagic(const Personal::Selection&) override;
    bool Favorites(std::span<const Favorite>) override;
    bool Globals(const PersonalState&) override;
    bool Effects(const Personal::Restore&) override;
    std::optional<PersonalCondition> Condition() override;
    bool Finish(const PersonalState&, const Personal::Adjustments&) override;
    [[nodiscard]] EquipmentRead Equipment() override;
    [[nodiscard]] EquipmentAccess Unequip(const Quantity& aWorn) override;
    [[nodiscard]] EquipmentAccess Supply(const Quantity& aCarried, const Quantity& aWorn) override;
    [[nodiscard]] EquipmentAccess Equip(const Quantity& aCarried, const Quantity& aWorn) override;
    void ClearFade() override
    {
        ++fades;
    }
    bool prepared{};
    [[nodiscard]] LoadUpdate BeginLoad(std::string_view aFile, bool aAttached);
    [[nodiscard]] LoadUpdate FinishLoad(std::string_view aFile = kFile, bool aAttached = true);
};
} // namespace Coop::Tests
