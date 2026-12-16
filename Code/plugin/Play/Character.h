#pragma once
#include <join/CharacterPort.h>

namespace Coop::Runtime
{
class PlayerState final : public CharacterPort
{
  public:
    [[nodiscard]] static QuestStates ReadScriptFields();
    std::optional<PersonalState> ReadPersonal() override;
    std::optional<CharacterSheet> ReadTalents(CharacterSheet) override;
    std::optional<ShoutLists> SetBase(const CharacterSheet&) override;
    bool SetSkills(const CharacterSheet&) override;
    bool AddShouts(std::span<const uint32_t>) override;
    bool Learned(CharacterSheet&) override;
    std::string TalentName(uint32_t aForm) override;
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
};
} // namespace Coop::Runtime
