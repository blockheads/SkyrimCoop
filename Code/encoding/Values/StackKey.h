#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <algorithm>
#include <cmath>
#include <compare>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Coop
{
struct StackEffect
{
    ItemId effect{};
    float magnitude{};
    int32_t area{};
    int32_t duration{};
    float cost{};
    template <class T> void Fields(T& a) noexcept
    {
        a(effect, magnitude, area, duration, cost);
    }
    auto operator<=>(const StackEffect&) const = default;
};

// A created enchantment travels by effects. Its game-local form number is never a key.
struct StackKey
{
    StackKey() = default;
    // A bare form names only its plain stack. There is no reverse conversion that drops extra data.
    explicit StackKey(ItemId aBase) : base(aBase)
    {
    }
    ItemId base{};
    ItemId owner{};
    ItemId enchantment{};
    ItemId poison{};
    SubjectId alias{}; // Owning quest form and alias index, including non-quest-object bindings.
    float health{};
    std::optional<float> charge;
    uint16_t enchantCharge{};
    uint32_t poisonCount{};
    int32_t soul{};
    std::string name;
    bool removeOnUnequip{};
    bool weapon{};
    bool worn{};
    bool wornLeft{};
    bool quest{};
    bool cannotWear{};
    std::vector<StackEffect> effects;

    [[nodiscard]] bool HasBinding() const
    {
        return quest || alias != SubjectId{};
    }
    [[nodiscard]] bool RequiresActorState() const
    {
        return HasBinding() || worn || wornLeft || cannotWear;
    }
    [[nodiscard]] bool Finite() const
    {
        return std::isfinite(health) && (!charge || std::isfinite(*charge)) &&
               std::ranges::all_of(effects, [](const StackEffect& aEffect) {
                   return std::isfinite(aEffect.magnitude) && std::isfinite(aEffect.cost);
               });
    }
    [[nodiscard]] bool WellFormed() const
    {
        const auto aliasQuest = static_cast<uint64_t>(alias) >> 32;
        if (alias != SubjectId{} && (!aliasQuest || aliasQuest >= 0xff000000))
            return false;
        return base != ItemId{} && Finite() && health >= 0 && (!charge || *charge >= 0) && soul >= 0 && soul <= 5 &&
               name.size() <= UINT16_MAX && name.find('\0') == std::string::npos && effects.size() <= 256 &&
               std::ranges::all_of(effects, [](const StackEffect& aEffect) { return aEffect.effect != ItemId{}; });
    }
    template <class T> void Fields(T& a) noexcept
    {
        a(base, Wire::Present(owner, enchantment, poison, health, enchantCharge, poisonCount, soul, name, alias), charge,
          removeOnUnequip, weapon, worn, wornLeft, quest, cannotWear, Wire::List(effects, 256));
        // A NaN cannot participate in the bag's ordering. Leave an invalid key for validation.
        if constexpr (T::kReading)
            if (!Finite())
                *this = {};
    }
    auto operator<=>(const StackKey&) const = default;
};

using Bag = std::map<StackKey, int32_t>;
} // namespace Coop
