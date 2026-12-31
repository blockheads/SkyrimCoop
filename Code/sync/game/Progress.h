#pragma once
#include <join/ProgressPort.h>
#include <join/rules/Progress.h>

namespace Coop
{
class Game;
struct ScriptCheckpoint;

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
    struct Reading;
    ProgressResult Defer(uint64_t aNow);
    [[nodiscard]] ProgressResult Store(ProgressPort& aPort, const Character& aLast, ProgressFile aFailed);
    [[nodiscard]] ProgressResult SamplePractice(const Reading& aRead);
    [[nodiscard]] ProgressResult ReadSheet(const Reading& aRead);
    [[nodiscard]] bool Queue(ScriptPlan aPlan, const Reading& aRead);
    void TakeReward(ScriptCheckpoint& aCheckpoint, const ScriptViews& aViews, uint64_t aNow);
    [[nodiscard]] ProgressResult Keep(const Reading& aRead, Character aCurrent, ProgressPlan aPlan);
    WorldId m_world{};
    std::optional<Character> m_last;
    // A bag checkpoint can lead the host. A newly bound quest can reach the host before the file.
    std::optional<CharacterSheet> m_reported;
    ScriptHistory m_scripts;
    ProgressStamp m_handled;
    uint64_t m_lastNameRead{};
    SkillExperience m_practice{};
    std::optional<uint64_t> m_lastSkillRead, m_lastScriptCheck;
    ProgressFile m_file{};
    std::optional<uint64_t> m_unavailable;
};
} // namespace Coop
