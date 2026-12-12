#pragma once
#include <join/CharacterTypes.h>
#include <span>
#include <string>

namespace Coop
{
// Scoped to one main-thread call. No native list, form or effect survives that call.
struct CharacterPort
{
    virtual ~CharacterPort() = default;
    virtual std::optional<PersonalState> ReadPersonal() = 0;
    virtual std::optional<CharacterSheet> ReadTalents(CharacterSheet) = 0;
    virtual std::optional<ShoutLists> SetBase(const CharacterSheet&) = 0;
    virtual bool SetSkills(const CharacterSheet&) = 0;
    virtual bool AddShouts(std::span<const uint32_t>) = 0;
    virtual bool Learned(CharacterSheet&) = 0;
    virtual std::string TalentName(uint32_t aForm) = 0;
    virtual bool SetLearned(const TalentChanges&) = 0;
    virtual bool Knowledge(CharacterSheet&) = 0;
    virtual bool SetKnowledge(const KnowledgeChanges&) = 0;
    virtual std::array<uint32_t, 3> HeldMagic() = 0;
    virtual bool SelectMagic(const Personal::Selection&) = 0;
    virtual bool Favorites(std::span<const Favorite>) = 0;
    virtual bool Globals(const PersonalState&) = 0;
    virtual bool Effects(const Personal::Restore&) = 0;
    virtual std::optional<PersonalCondition> Condition() = 0;
    virtual bool Finish(const PersonalState&, const Personal::Adjustments&) = 0;
};
} // namespace Coop
