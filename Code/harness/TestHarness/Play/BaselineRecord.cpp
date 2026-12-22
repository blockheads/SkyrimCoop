#include <TestHarness/Play/BaselineRecord.h>
#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <join/rules/PortableForm.h>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace TestHarness::Baseline
{
using Json = nlohmann::json;

std::string Form(uint32_t aId)
{
    return std::format("{:X}:{:X}", aId >> 24, aId & 0xffffff);
}

namespace
{
// Preserve the old diagnostic id across load orders with matching plugin indices.
// Only the full native mixture is used by gameplay.
uint32_t RecipeId(const Coop::Mixture& aMixture)
{
    std::vector<std::array<uint32_t, 5>> keys;
    for (const auto& effect : aMixture.effects)
    {
        const auto form = static_cast<uint32_t>(effect.effect);
        keys.push_back({form >> 24, form & 0xffffff, std::bit_cast<uint32_t>(effect.magnitude),
                        static_cast<uint32_t>(effect.area), static_cast<uint32_t>(effect.duration)});
    }
    std::ranges::sort(keys);
    uint32_t hash = 2166136261u;
    const auto mix = [&](uint32_t aWord) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            hash = (hash ^ ((aWord >> shift) & 0xff)) * 16777619u;
    };
    mix(aMixture.poison);
    for (const auto& key : keys)
        for (const auto word : key)
            mix(word);
    return hash;
}

std::string Item(const Coop::StackKey& aStack)
{
    if (aStack.base == Coop::kBrewed && aStack.mixture)
        return std::format("FFFFFFFE:{:X}", RecipeId(*aStack.mixture));
    return Form(static_cast<uint32_t>(aStack.base));
}

Json Forms(const std::vector<uint32_t>& aForms)
{
    auto result = Json::array();
    for (const auto id : aForms)
        result.push_back(Form(id));
    return result;
}

Json Values(const std::map<uint8_t, float>& aValues)
{
    auto result = Json::object();
    for (const auto& [index, value] : aValues)
        result[std::to_string(index)] = value;
    return result;
}

Json Scripts(const Coop::QuestStates& aQuests)
{
    auto result = Json::object();
    for (const auto& [id, quest] : aQuests)
    {
        auto variables = Json::object();
        for (const auto& field : quest.fields)
        {
            switch (field.kind)
            {
            case Coop::FieldKind::Boolean:
                variables[field.name] = field.bits != 0;
                break;
            case Coop::FieldKind::Integer:
                variables[field.name] = std::bit_cast<int32_t>(field.bits);
                break;
            case Coop::FieldKind::Float:
            case Coop::FieldKind::ElapsedDays:
                variables[field.name] = std::bit_cast<float>(field.bits);
                break;
            case Coop::FieldKind::Race:
                break;
            }
        }
        auto& row = result[Form(id)];
        row["variables"] = std::move(variables);
        if (!quest.clocksKnown)
            continue;
        auto timers = Json::array();
        if (quest.real.ticks)
            timers.push_back(quest.real.once ? "RegisterForSingleUpdate" : "RegisterForUpdate");
        if (quest.game.ticks)
            timers.push_back(quest.game.once ? "RegisterForSingleUpdateGameTime" : "RegisterForUpdateGameTime");
        row["timers"] = std::move(timers);
    }
    return result;
}
} // namespace

Json Personal(const Coop::PersonalState& aState)
{
    auto items = Json::array();
    for (const auto& favorite : aState.favorites)
        items.push_back({{"item", Item(favorite.stack)}, {"hotkey", favorite.key}});
    auto globals = Json::object();
    for (const auto& [type, bytes] : aState.globals)
        globals[std::to_string(type)] = bytes.size();
    std::set<std::string> effects, cooldowns;
    for (const auto& effect : aState.effects)
        effects.insert(Form(effect.spell));
    for (const auto& [id, seconds] : aState.cooldowns)
        cooldowns.insert(Form(id));
    return {{"present", true}, {"favorite_items", std::move(items)}, {"globals", std::move(globals)},
            {"damage", aState.damage}, {"effect_spells", effects}, {"cooldown_spells", cooldowns},
            {"trainings", aState.training}, {"first_person", aState.firstPerson}};
}

Json Record(const Coop::CharacterSheet& aSheet, const Coop::Bag& aBag)
{
    // What the character knows: its added spells and its saved base's (type 22), read by the join's own parser.
    auto spells = aSheet.spells;
    uint32_t race{};
    Coop::PortableForm::References forms;
    const bool parsed = Coop::PortableForm::InspectBase(aSheet.base, forms).has_value();
    for (const auto& [id, type] : forms)
        if (type == 22 && id && !std::ranges::contains(spells, id))
            spells.push_back(id);
        else if (type == 14 && id && !race)
            race = id;
    auto perks = Json::array();
    for (const auto& [id, rank] : aSheet.perks)
        perks.push_back(Form(id));
    auto skills = Json::array();
    for (const auto& skill : aSheet.skills)
        skills.push_back(skill.level);
    auto tints = Json::array();
    for (const auto& tint : aSheet.tints)
        tints.push_back({{"name", tint.Name}, {"type", tint.Type}, {"color", tint.Color}, {"alpha", tint.Alpha}});
    auto ingredients = Json::object();
    for (const auto& [id, knowledge] : aSheet.ingredients)
        ingredients[Form(id)] = knowledge.effects;

    // Worn, favorited and decorated stacks of the same item all count towards the player's total.
    std::map<std::string, int64_t> items;
    std::set<uint32_t> recipes;
    for (const auto& [stack, count] : aBag)
    {
        items[Item(stack)] += count;
        if (stack.mixture)
            recipes.insert(RecipeId(*stack.mixture));
    }
    const auto& own = aSheet.personal;
    return {{"name", aSheet.name}, {"level", aSheet.level}, {"base_bytes", aSheet.base.size()},
            {"perk_points", aSheet.perkPoints}, {"perks", std::move(perks)}, {"skills", std::move(skills)},
            {"spells", Forms(spells)}, {"base_parsed", parsed}, {"race", Form(race)}, {"words", Forms(aSheet.words)}, {"weight", aSheet.weight},
            {"values", Values(aSheet.values)}, {"permanent_values", Values(aSheet.permanent)},
            {"tints", std::move(tints)}, {"ingredient_effects", std::move(ingredients)},
            {"enchantments", Forms(aSheet.enchantments)}, {"knowledge_present", true},
            {"items", items}, {"recipes", recipes}, {"own", Personal(own)}, {"system_quests", Scripts(own.scripts)},
            {"magic", {{"left", Form(own.leftSpell)}, {"right", Form(own.rightSpell)}, {"shout", Form(own.voice)}}}};
}
} // namespace TestHarness::Baseline
