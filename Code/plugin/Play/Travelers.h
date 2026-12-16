#pragma once
#include <Play/LocalCharacters.h>
#include <Values/WorldSave.h>
#include <cstdint>
#include <join/ProgressPort.h>
#include <join/rules/Travelers.h>
#include <optional>
#include <string_view>
#include <vector>

namespace Coop::Runtime
{
// Between frames, one instance per local Steam account. Load or capture binds the account before Store.
class Travelers final : public ProgressPort
{
  public:
    // Use explicit IDs for a new or already authenticated character. Use CurrentPlayer for a solo import.
    [[nodiscard]] std::optional<Character> CapturePlayer(uint64_t aAccount, CharacterId aId, StoryId aStory,
                                                         ActorLife aBody);
    [[nodiscard]] std::optional<Character> HostPlayer(uint64_t aAccount, const WorldSave* apRecords);
    [[nodiscard]] std::optional<Character> CurrentPlayer(uint64_t aAccount, const WorldSave* apRecords,
                                                         ActorLife aBody);

    [[nodiscard]] std::vector<Character> Load(uint64_t aAccount);
    [[nodiscard]] ProgressStamp ProgressRevision() override;
    [[nodiscard]] std::optional<SkillExperience> ReadPractice() override;
    [[nodiscard]] QuestStates ReadScriptFields() override;
    [[nodiscard]] std::optional<Character> ReadProgress(const Character& aSelected, ActorLife aBody,
                                                        bool aHosting) override;
    [[nodiscard]] bool Stored(const Character& aCharacter) override;
    [[nodiscard]] bool Store(const Character& aCharacter) override;

    // Zero signals an unavailable random source. Read Problem before the next operation.
    [[nodiscard]] CharacterId NewCharacterId();
    [[nodiscard]] WorldId NewWorldId();
    [[nodiscard]] std::string_view Problem() const noexcept
    {
        return m_problem;
    }

  private:
    bool Bind(uint64_t aAccount);
    const LocalCharacters* Profiles();
    std::optional<Character> FromSave(uint64_t aAccount, const WorldSave* apRecords, ActorLife aBody, TravelerUse aUse);
    std::optional<Character> Failed(std::string_view aProblem);
    uint64_t RandomId();

    uint64_t m_account{};
    std::optional<LocalCharacters> m_profiles;
    std::string_view m_problem;
};
} // namespace Coop::Runtime
