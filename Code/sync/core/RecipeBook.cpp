#include <core/RecipeBook.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <bit>
#include <tuple>

namespace
{
// An effect as the recipe's identity reads it: no cost.
auto Key(const Inventory::EffectItem& acEffect) noexcept
{
    return std::tuple(acEffect.EffectId.ModId, acEffect.EffectId.BaseId, std::bit_cast<uint32_t>(acEffect.Magnitude), acEffect.Area,
                      acEffect.Duration);
}

std::vector<Inventory::EffectItem> Sorted(std::vector<Inventory::EffectItem> aEffects) noexcept
{
    std::ranges::sort(aEffects, [](const auto& acLhs, const auto& acRhs) { return Key(acLhs) < Key(acRhs); });
    return aEffects;
}
} // namespace

bool SameRecipe(const Recipe& acLhs, const Recipe& acRhs) noexcept
{
    if (acLhs.IsPoison != acRhs.IsPoison || acLhs.Effects.size() != acRhs.Effects.size())
        return false;
    return std::ranges::equal(Sorted(acLhs.Effects), Sorted(acRhs.Effects), [](const auto& acL, const auto& acR) { return Key(acL) == Key(acR); });
}

GameId RecipeId(const Recipe& acRecipe) noexcept
{
    // FNV-1a over the poison flag and the sorted effects.
    uint32_t hash = 2166136261u;
    const auto cMix = [&hash](uint32_t aValue) {
        for (int i = 0; i < 4; ++i)
        {
            hash ^= (aValue >> (i * 8)) & 0xFF;
            hash *= 16777619u;
        }
    };
    cMix(acRecipe.IsPoison);
    for (const auto& cEffect : Sorted(acRecipe.Effects))
        std::apply([&](auto... aValues) { (cMix(static_cast<uint32_t>(aValues)), ...); }, Key(cEffect));
    return GameId(Recipe::kModId, hash);
}

GameId RecipeBook::Learn(const Recipe& acRecipe, uint32_t aFormId) noexcept
{
    const GameId cId = RecipeId(acRecipe);
    std::scoped_lock _{m_lock};
    if (aFormId)
        m_forms[cId] = aFormId;
    if (const auto it = m_index.find(cId); it != m_index.end())
    {
        if (!SameRecipe(m_recipes[it->second], acRecipe))
            spdlog::warn("RecipeBook: two recipes share id {:X}; the first is kept", cId.BaseId);
        return cId;
    }
    m_index.emplace(cId, m_recipes.size());
    m_recipes.push_back(acRecipe);
    return cId;
}

std::optional<Recipe> RecipeBook::Find(const GameId& acId) const noexcept
{
    std::scoped_lock _{m_lock};
    const auto it = m_index.find(acId);
    return it != m_index.end() ? std::optional(m_recipes[it->second]) : std::nullopt;
}

uint32_t RecipeBook::FormFor(const GameId& acId, const RecipeOf& acRecipeOf, const Make& acMake) noexcept
{
    const auto cRecipe = Find(acId);
    if (!cRecipe)
    {
        spdlog::warn("RecipeBook: no recipe {:X} here", acId.BaseId);
        return 0;
    }
    uint32_t made = 0;
    {
        std::scoped_lock _{m_lock};
        if (const auto it = m_forms.find(acId); it != m_forms.end())
            made = it->second;
    }
    // A created form goes once nothing holds it: the one made before only while it is still that potion.
    if (const auto cMade = made ? acRecipeOf(made) : std::nullopt; cMade && SameRecipe(*cMade, *cRecipe))
        return made;
    made = acMake(*cRecipe);
    if (!made)
        spdlog::warn("RecipeBook: recipe {:X} not made here", acId.BaseId);
    else
        Learn(*cRecipe, made);
    return made;
}

std::vector<Recipe> RecipeBook::Unsent(size_t& aSent) const noexcept
{
    std::scoped_lock _{m_lock};
    if (aSent >= m_recipes.size())
        return {};
    std::vector unsent(m_recipes.begin() + static_cast<ptrdiff_t>(aSent), m_recipes.end());
    aSent = m_recipes.size();
    return unsent;
}

std::vector<Recipe> RecipeBook::Of(const Inventory& acInventory) const noexcept
{
    std::vector<Recipe> recipes;
    for (const auto& cEntry : acInventory.Entries)
        for (const GameId& cId : {cEntry.BaseId, cEntry.ExtraPoisonId})
            if (IsRecipeId(cId))
                if (auto recipe = Find(cId); recipe && std::ranges::none_of(recipes, [&](const Recipe& acHeld) { return SameRecipe(acHeld, *recipe); }))
                    recipes.push_back(std::move(*recipe));
    return recipes;
}
