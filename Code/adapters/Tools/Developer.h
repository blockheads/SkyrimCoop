#pragma once
#include <tools/DeveloperPort.h>

namespace Coop::Native
{
class ActorCopies;

class Developer final : public DeveloperPort
{
  public:
    explicit Developer(ActorCopies& aCopies) : m_copies(aCopies)
    {
    }

    void Console(const std::string& aLine) override;
    [[nodiscard]] bool GodMode() const override;
    void GodMode(bool aOn) override;
    void KillMoveChance(std::optional<uint8_t> aPercent) override;
    void KillHostiles() override;
    [[nodiscard]] uint32_t ReferenceId(const ActorKey* apCopy) override;
    void Horses(const ActorKey* apCopy, const HorseOrder& aOrder) override;

    [[nodiscard]] static std::optional<uint8_t> Chance();
    // Nothing when either form is not an actor.
    [[nodiscard]] static std::optional<KillMoveFacts> ReadKill(void* apSubject, void* apTarget);

  private:
    ActorCopies& m_copies;
};
} // namespace Coop::Native
