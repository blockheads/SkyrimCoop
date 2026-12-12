#pragma once
#include <Values/WorldSave.h>
#include <join/CharacterTypes.h>
#include <optional>

namespace Coop
{
// Native reads and local profiles for one installed character, between frames.
struct ProgressPort
{
    virtual ~ProgressPort() = default;
    [[nodiscard]] virtual ProgressStamp ProgressRevision() = 0;
    [[nodiscard]] virtual std::optional<SkillExperience> ReadPractice() = 0;
    [[nodiscard]] virtual QuestStates ReadScriptFields() = 0;
    [[nodiscard]] virtual std::optional<Character> ReadProgress(const Character& aSelected, ActorLife aBody,
                                                                bool aHosting) = 0;
    [[nodiscard]] virtual bool Stored(const Character& aCharacter) = 0;
    [[nodiscard]] virtual bool Store(const Character& aCharacter) = 0;
};
} // namespace Coop
