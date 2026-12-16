#pragma once
#include <NoCopyMove.h>
#include <Values/Sorcery.h>
#include <adapters/Inventory/Stacks.h>
#include <set>

namespace Coop::Native
{
[[nodiscard]] bool ReadSpell(SpellLanding& aEvent, const MagicItem& aSpell, const TESBoundObject* apSource);

// Own the manager reference until the native add has either failed or taken the spell.
class LandingSpell
{
  public:
    explicit LandingSpell(const SpellLanding& aEvent);
    ~LandingSpell();
    NO_COPY_MOVE(LandingSpell);

    [[nodiscard]] MagicItem* Get() const
    {
        return m_spell;
    }
    void Applied(std::set<uint32_t>& aHeld);

  private:
    std::optional<StackBase> m_brew;
    EnchantmentItem* m_enchantment{};
    bool m_weapon{};
    MagicItem* m_spell{};
};
} // namespace Coop::Native
