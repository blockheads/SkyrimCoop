#pragma once
#include <Play/NewCharacter.h>
#include <Play/PlaySession.h>
#include <join/CharacterMenu.h>

namespace Coop::Runtime
{
// Steam and local admission drive the same picker between frames.
class CharacterMenu final : private CharacterMenuPort, public Coop::CharacterMenu
{
  public:
    CharacterMenu(NetworkGame& aNetwork, PlaySession& aSession, NewCharacter& aCreator)
        : Coop::CharacterMenu(static_cast<CharacterMenuPort&>(*this)), m_network(aNetwork), m_session(aSession),
          m_creator(aCreator)
    {
    }

  private:
    [[nodiscard]] MenuStatus Status() const override;
    [[nodiscard]] const std::optional<Catalogue>& Offer() const override;
    [[nodiscard]] std::vector<Character> LoadProfiles(uint64_t aAccount) override;
    [[nodiscard]] PlayerCapture Capture(uint64_t aAccount, CharacterSourceRow aSource) override;
    [[nodiscard]] bool BackUp() override;
    void ForgetBackup() override;
    [[nodiscard]] bool StartCreation() override;
    [[nodiscard]] CreationUpdate PumpCreation() override;
    void CancelCreation() override;
    void Displaced() override;
    [[nodiscard]] bool Choose(const Selection& aSelection) override;
    void Selected() override;
    void Leave(GuestDeparture aCause) override;

    NetworkGame& m_network;
    PlaySession& m_session;
    NewCharacter& m_creator;
};
} // namespace Coop::Runtime
