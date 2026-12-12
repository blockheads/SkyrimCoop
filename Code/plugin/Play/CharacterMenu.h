#pragma once
#include <Play/NewCharacter.h>
#include <Play/PlaySession.h>
#include <join/rules/JoinPanel.h>

namespace Coop::Runtime
{
// Keep the exact records that produced the picker, including the game left for the creation room.
class CharacterMenu
{
  public:
    CharacterMenu(NetworkGame& aNetwork, PlaySession& aSession, NewCharacter& aCreator)
        : m_network(aNetwork), m_session(aSession), m_creator(aCreator)
    {
    }
    void Start(uint64_t aAccount);
    void Stop();
    void Notice(JoinReason aReason, std::string_view aText = {});
    void Observe();
    void Respond(const JoinDecision& aInput);
    [[nodiscard]] JoinFacts Facts(RoomState aRoom) const;
    [[nodiscard]] bool Creating() const
    {
        return m_creating;
    }
    [[nodiscard]] JoinReason Reason() const
    {
        return m_reason;
    }

  private:
    void Offer();
    bool Select(const PickRow& aRow);
    void Create();
    void FinishCreation();
    NetworkGame& m_network;
    PlaySession& m_session;
    NewCharacter& m_creator;
    uint64_t m_account{};
    uint64_t m_revision{};
    std::optional<uint64_t> m_dismissed;
    std::optional<Character> m_current;
    std::optional<Character> m_created;
    std::vector<Character> m_local;
    std::vector<PickRow> m_rows;
    bool m_offered{};
    bool m_creating{};
    bool m_sent{};
    JoinReason m_reason{};
    std::string m_detail;
};
} // namespace Coop::Runtime
