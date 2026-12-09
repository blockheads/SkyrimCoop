#pragma once

#include <crime/ICrimeBridge.h>

#include <NoCopyMove.h>

class CrimeBridge final : public ICrimeBridge
{
  public:
    CrimeBridge() = default;
    ~CrimeBridge() override;
    NO_COPY_MOVE(CrimeBridge);

    void SetRole(Role) noexcept override;
    std::vector<CrimeRequest> TakeActions() noexcept override;
    [[nodiscard]] std::vector<CrimeGold> ReadGold() const noexcept override;
    void ApplyGold(const std::vector<CrimeGold>&) noexcept override;
    bool Judge(const CopyActor& acActor, const CrimeRequest&) noexcept override;
    void AskWitnesses(const CopyActor& acActor) noexcept override;
    [[nodiscard]] bool PartyIsCriminalTo(uint32_t aActorFormId) const noexcept override;
    void LockCaught(uint32_t aAttempt) noexcept override;
    std::vector<CrimeConfiscation> TakeConfiscations() noexcept override;
    void Confiscate(const CrimeConfiscation&) noexcept override;
    void UpdatePlayers(std::span<const uint32_t> aActorFormIds) noexcept override;
    std::vector<CrimeReport> TakeReports() noexcept override;
    void ShowReport(const CrimeReport&) noexcept override;
    std::vector<uint32_t> TakeFinedFighters() noexcept override;

  private:
    std::vector<CrimeGold> m_reactionState;
    std::vector<uint32_t> m_players;
};
