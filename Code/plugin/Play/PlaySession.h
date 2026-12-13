#pragma once
#include <Play/Difficulty.h>
#include <Play/Travelers.h>
#include <game/PlaySession.h>

namespace Coop::Runtime
{
class PlaySession final : private PlayPort
{
  public:
    explicit PlaySession(NetworkGame& aNetwork) : m_network(aNetwork), m_play(aNetwork, *this)
    {
    }
    explicit PlaySession(Visit& aVisit) : m_network(aVisit.Network()), m_play(aVisit, *this)
    {
    }

    [[nodiscard]] uint16_t Host(uint64_t aAccount)
    {
        return m_play.Host(aAccount);
    }
    void Joining(uint64_t aAccount)
    {
        m_difficulty.Begin();
        m_play.Joining(aAccount);
    }
    void Selected()
    {
        m_play.Selected();
    }
    void BetweenFrames(bool aCreating = false);
    void Leave(GuestDeparture aCause = GuestDeparture::Quit, uint64_t aNextLobby = 0)
    {
        m_play.Leave(aCause, aNextLobby);
    }
    [[nodiscard]] bool Idle() const
    {
        return m_play.Idle();
    }
    [[nodiscard]] bool Leaving() const
    {
        return m_play.Leaving();
    }
    [[nodiscard]] bool Stalled() const
    {
        return m_play.Stalled();
    }
    [[nodiscard]] Travelers& Profiles()
    {
        return m_profiles;
    }
    [[nodiscard]] uint64_t TakeInvite()
    {
        return m_play.TakeInvite();
    }
    void Displaced()
    {
        m_play.Displaced();
    }
    [[nodiscard]] const std::string& Problem() const
    {
        return m_play.Problem();
    }

  private:
    PlayFrame Pump(Game* apGame) override;
    PartyArchive& Archive() override;
    HostPlayer ReadHost(uint64_t aAccount, const WorldSave* apRecords) override;
    void BindInput(std::shared_ptr<GameInput> aInput) override;
    void BeginSaves(SaveMode aMode, WorldId aWorld) override;
    std::shared_ptr<const SaveAccess> PublishSaves(std::shared_ptr<const std::string> aRecords) override;
    void DrainSaves() override;
    std::optional<Character> TakeGuest() override;
    ProgressPort& ProgressSource() override
    {
        return m_profiles;
    }
    LoadResult RestoreBackup() override;
    void ClearFade() override;
    void ClearRefusedLoad() override;
    void RequestMainMenu() override;
    void EndVisit() override;
    void Notify(std::string_view aMessage) override;

    NetworkGame& m_network;
    Difficulty m_difficulty;
    Travelers m_profiles;
    Coop::PlaySession m_play;
};
} // namespace Coop::Runtime
