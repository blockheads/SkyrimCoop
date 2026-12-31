#pragma once
#include <Values/ActorPresentation.h>
#include <Values/CharacterSheet.h>
#include <Values/StackKey.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <set>
#include <string_view>
#include <tools/PartyTypes.h>

namespace Coop
{
class HostTools
{
  public:
    explicit HostTools(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    void Refuse(GameLoop, PlayerId aPlayer, std::string_view aReason);
    void Spent(GameLoop, PlayerId aPlayer, int64_t aGold);
    void PartyItem(GameLoop, const StackKey& aItem, std::string_view aFormName, PlayerId aFinder);
    void Command(GameLoop, PlayerId aPlayer, std::string_view aCommand);
    [[nodiscard]] const PartyProfiles& Members() const
    {
        return m_members;
    }
    void Enter(GameLoop, PlayerId aPlayer);
    void Wait(GameLoop, PlayerId aPlayer, ActorLife aBody, const std::optional<CharacterSheet>& aSheet);
    void Join(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive, const std::optional<CharacterSheet>& aSheet,
              const ActorRecord* apActor, bool aDirect);
    void Snapshot(GameLoop, PlayerId aRecipient, PlayerId aMember, bool aAlive, const ActorRecord* apActor);
    void Leave(GameLoop, PlayerId aPlayer);
    void Life(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive);
    void Sheet(GameLoop, PlayerId aPlayer, const CharacterSheet& aSheet, bool aAlive);
    void Observe(GameLoop, const ActorRecord& aActor);
    void BugReport(GameLoop, PlayerId aSender, const std::string& aText, uint64_t aNow);
    void DevCommand(GameLoop, PlayerId aSender, const std::string& aLine, ActorLife aBody);
    void Say(GameLoop, PlayerId aSender, const std::string& aText);
    void SetDifficulty(GameLoop, PlayerId aSender, uint32_t aDifficulty);
    void RestoreDifficulty(GameLoop, std::optional<uint32_t> aDifficulty);
    [[nodiscard]] std::optional<uint32_t> Difficulty() const
    {
        return m_difficulty;
    }

  private:
    void Update(PlayerId aPlayer, const PartyProfile& aProfile);
    HostOutput m_out;
    PlayerId m_host;
    PartyProfiles m_members;
    std::set<PlayerId> m_entering;
    uint64_t m_nextReport{};
    std::optional<uint32_t> m_difficulty;
};
} // namespace Coop
