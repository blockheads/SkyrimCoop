#pragma once
#include <fake/FakeCopies.h>
#include <fake/FakeInventory.h>
#include <join/CharacterPort.h>
#include <join/SavePort.h>
#include <join/rules/LoadProof.h>

namespace Coop::Tests
{
struct FakeSave final : SavePort, CharacterPort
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

    // 442580 reports a BGSSaveLoadFile with the extension even for a load submitted by stem.
    [[nodiscard]] static LoadProof NativeLoad(std::string_view aExpected, std::string_view aEntered)
    {
        LoadProof proof;
        proof.nameMatches = MatchesTransfer(aEntered, aExpected);
        proof.prepared = true;
        proof.finished = true;
        proof.recordsMatch = true;
        proof.world = true;
        return proof;
    }
    NativeSave saved, loaded;
    Bag inherited;
    std::function<void()> onSave;
    [[nodiscard]] bool CanSave() const override
    {
        return available;
    }
    [[nodiscard]] bool Save(SaveKey aKey, const std::string& aRecords) override;
    [[nodiscard]] LoadResult Load(SaveKey aKey, const NativeSave& aFiles) override;
    bool refuseEquipment{}, refusePersonal{};
    int equipmentCalls{};
    std::vector<std::string> calls;
    CharacterSheet inheritedSheet;
    ShoutLists shouts;
    TalentChanges talents;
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
    std::optional<PersonalState> ReadPersonal() override
    {
        return inheritedSheet.personal;
    }
    std::optional<CharacterSheet> ReadTalents(CharacterSheet aSeen) override
    {
        auto current = inheritedSheet;
        current.personal = std::move(aSeen.personal);
        return current;
    }
    std::optional<ShoutLists> SetBase(const CharacterSheet&) override;
    bool SetSkills(const CharacterSheet&) override;
    bool AddShouts(std::span<const uint32_t>) override;
    bool Learned(CharacterSheet&) override;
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
    void FinishLoad();
};
} // namespace Coop::Tests
