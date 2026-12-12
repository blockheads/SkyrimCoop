#pragma once
#include <join/ProgressPort.h>
#include <join/rules/Progress.h>

namespace Coop
{
class Game;

// One installed player. The last complete read doubles as the retry buffer for a failed guest write.
class Progress
{
  public:
    void Start(WorldId aWorld, Character aSelected, ProgressStamp aRevision);
    [[nodiscard]] bool Active() const
    {
        return m_last.has_value();
    }
    [[nodiscard]] ProgressResult Capture(Game& aGame, ProgressPort& aPort, bool aHosting, uint64_t aNow,
                                         ProgressBoundary aBoundary);

  private:
    [[nodiscard]] const QuestStates& ReportedFields() const;
    [[nodiscard]] bool ReportFields(Game& aGame, ActorLife aBody, const QuestStates& aSeen);

    WorldId m_world{};
    std::optional<Character> m_last;
    // A bag checkpoint can lead the host. A newly bound quest can reach the host before the file.
    std::optional<CharacterSheet> m_reported;
    // Only the quest rows need a separate baseline after the first sparse edit.
    std::optional<QuestStates> m_sentScripts;
    bool m_fileNewer{}; // Which snapshot to keep when the VM omits a busy binding.
    ProgressStamp m_handled;
    uint64_t m_lastNameRead{};
    SkillExperience m_practice{};
    std::optional<uint64_t> m_lastSkillRead, m_lastScriptCheck;
    ProgressFile m_file{};
    std::optional<uint64_t> m_unavailable;
};
} // namespace Coop
