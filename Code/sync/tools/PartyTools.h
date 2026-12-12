#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <string_view>
#include <tools/PartyTypes.h>
#include <vector>

namespace Coop
{
// Serial game inputs. Submit returns commands for the local owner to dispatch.
class PartyTools
{
  public:
    PartyTools(Session& aSession, PlayerId aHost) : m_session(aSession), m_host(aHost)
    {
    }
    [[nodiscard]] ChatCommand Submit(std::string_view aText);
    void Refuse(std::string_view aReason);
    void ChooseDifficulty(uint32_t aChoice);
    [[nodiscard]] std::optional<uint32_t> Difficulty() const
    {
        return m_difficulty;
    }
    [[nodiscard]] std::string Name(PlayerId aPlayer) const;
    [[nodiscard]] std::vector<PartyRow> Roster() const;
    [[nodiscard]] const PartyProfiles& Members() const
    {
        return m_members;
    }
    [[nodiscard]] std::vector<ChatLine> DrainChat();

    void OnNotice(GameLoop, const NotifyMessage& aMessage);

  private:
    void Change(const MemberChange& aChange, const PartyProfile* apKiller = nullptr);
    void Add(ChatLine aLine);
    Session& m_session;
    PlayerId m_host;
    PartyProfiles m_members;
    std::vector<ChatLine> m_lines;
    std::optional<uint32_t> m_difficulty;
};
} // namespace Coop
