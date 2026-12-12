#pragma once
#include <Play/Progress.h>
#include <Play/Travelers.h>
#include <game/PlaySession.h>

namespace Coop::Runtime
{
class PlaySession final : private PlayPort
{
  public:
    explicit PlaySession(NetworkGame& aNetwork) : m_play(aNetwork, *this)
    {
    }
    explicit PlaySession(Visit& aVisit) : m_play(aVisit, *this)
    {
    }

    [[nodiscard]] uint16_t Host(uint64_t aAccount)
    {
        return m_play.Host(aAccount);
    }
    void Joining(uint64_t aAccount)
    {
        m_play.Joining(aAccount);
    }
    void Selected()
    {
        m_play.Selected();
    }
    // The VM callback can run on a worker. Only the main loop services the session.
    void Update()
    {
    }
    void BetweenFrames(bool aCreating = false)
    {
        m_play.BetweenFrames(aCreating);
    }
    void Leave(GuestDeparture aCause = GuestDeparture::Quit)
    {
        m_play.Leave(aCause);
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
    [[nodiscard]] std::vector<uint64_t> Invites()
    {
        return m_play.Invites();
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
    void PublishSaves(std::shared_ptr<const std::string> aRecords) override;
    void DrainSaves() override;
    std::optional<Character> TakeGuest() override;
    void Track(std::optional<Character> aCharacter) override;
    void Capture(Game& aGame, bool aHosting, ProgressBoundary aBoundary) override;
    LoadResult RestoreBackup() override;
    void ForgetBackup() override;
    void ClearFade() override;
    void RequestMainMenu() override;
    void EndVisit() override;
    void Notify(std::string_view aMessage) override;

    Travelers m_profiles;
    Progress m_progress;
    Coop::PlaySession m_play;
};
} // namespace Coop::Runtime
