#pragma once
#include <NoCopyMove.h>
#include <atomic>
#include <cstdint>
#include <join/CreationPort.h>
#include <memory>

namespace Coop::Native
{
// One active start. Between frames except for ChangedName, wired to the native naming intercept.
class Creation final : public CreationPort
{
  public:
    explicit Creation(StarterOutfit aOutfit) : m_outfit(aOutfit) {}
    ~Creation() override = default;
    NO_COPY_MOVE(Creation);

    [[nodiscard]] static bool MainMenu();
    [[nodiscard]] static bool RaceMenu();
    [[nodiscard]] static bool Loading();
    [[nodiscard]] CreationMenus Menus() const override;
    [[nodiscard]] bool Available() const override;
    [[nodiscard]] bool ReturnToMenu() override;
    [[nodiscard]] bool EnterRoom() override;
    [[nodiscard]] bool InRoom() const override;
    [[nodiscard]] bool Dress() override;
    [[nodiscard]] bool Dressed() const override;
    [[nodiscard]] bool OpenMenu() override;
    [[nodiscard]] bool WatchName() override;
    void ChangedName(uintptr_t aMenu, bool aNonempty);
    [[nodiscard]] bool Named() const override;
    [[nodiscard]] bool AddRaceSpells() override;
    [[nodiscard]] bool SpellsGiven() const override;
    [[nodiscard]] StartupProgress Startup() const override;
    void End() override;

    // A timed-out Papyrus call can still own a callback into this DLL.
    [[nodiscard]] static bool CallbacksIdle();

  private:
    [[nodiscard]] static bool Naming();

    StarterOutfit m_outfit;
    uint32_t m_character{};
    bool m_watching{};
    std::atomic<uintptr_t> m_expectedMenu;
    std::shared_ptr<std::atomic<bool>> m_spells;
};
} // namespace Coop::Native
