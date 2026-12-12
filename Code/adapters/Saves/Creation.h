#pragma once
#include <NoCopyMove.h>
#include <atomic>
#include <cstdint>
#include <memory>

namespace Coop::Native
{
// One active start. Between frames except for ChangedName, wired to the native naming intercept.
class Creation final
{
  public:
    Creation() = default;
    ~Creation() = default;
    NO_COPY_MOVE(Creation);

    [[nodiscard]] static bool Available();
    [[nodiscard]] static bool MainMenu();
    [[nodiscard]] static bool Loading();
    [[nodiscard]] bool InRoom() const;
    [[nodiscard]] bool Dressed() const; // Read only while waiting for the two equips.
    [[nodiscard]] static bool RaceMenu();
    [[nodiscard]] static bool Naming();
    [[nodiscard]] bool Named() const;
    [[nodiscard]] bool SpellsGiven() const;

    [[nodiscard]] bool EnterRoom();
    [[nodiscard]] bool Dress() const;
    [[nodiscard]] bool OpenMenu() const;
    [[nodiscard]] bool WatchName(); // On entering Customize.
    void ChangedName(uintptr_t aMenu, bool aNonempty);
    [[nodiscard]] bool AddRaceSpells();
    // On completion, failure or cancellation, before replacing the world.
    void End();

  private:
    uint32_t m_character{};
    uintptr_t m_menu{};
    std::atomic<uintptr_t> m_named{};
    std::shared_ptr<std::atomic<bool>> m_spells;
};
} // namespace Coop::Native
