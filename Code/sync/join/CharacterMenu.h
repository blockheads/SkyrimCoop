#pragma once
#include <NoCopyMove.h>
#include <join/CharacterMenuPort.h>
#include <join/rules/CharacterMenu.h>

namespace Coop
{
// Own the exact previews and imports until a choice is sent or the attempt is retired.
class CharacterMenu
{
  public:
    explicit CharacterMenu(CharacterMenuPort& aPort) : m_port(aPort)
    {
    }
    ~CharacterMenu() = default;
    NO_COPY_MOVE(CharacterMenu);
    void Start(uint64_t aAccount);
    void Stop();
    void Notice(JoinReason aReason, std::string_view aText = {});
    void Observe();
    void Respond(const JoinDecision& aInput);
    [[nodiscard]] JoinFacts Facts(RoomState aRoom) const;
    [[nodiscard]] bool Creating() const
    {
        return m_phase == MenuPhase::Creating || m_phase == MenuPhase::Cancelling;
    }
    [[nodiscard]] JoinReason Reason() const
    {
        return m_reason;
    }

  private:
    [[nodiscard]] bool SameOffer() const;
    [[nodiscard]] JoinFacts View(RoomState aRoom, const MenuStatus& aStatus) const;
    void ClearOffer();
    void Reset(MenuPhase aPhase);
    void Refresh(const MenuStatus& aStatus);
    [[nodiscard]] bool Select(const PickRow& aRow);
    void Create();
    void Pump();
    void End(GuestDeparture aCause);
    void FailCreation(std::string_view aProblem = {});

    CharacterMenuPort& m_port;
    MenuPhase m_phase{};
    uint64_t m_account{};
    uint64_t m_revision{};
    std::optional<uint64_t> m_dismissed;
    std::optional<uint64_t> m_unreadySince;
    std::optional<Catalogue> m_offer;
    std::optional<Character> m_current, m_created;
    bool m_waitForItems{};
    std::vector<Character> m_local;
    std::vector<PickRow> m_rows;
    JoinReason m_reason{};
    std::string m_detail, m_warning;
};
} // namespace Coop
