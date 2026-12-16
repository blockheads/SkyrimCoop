#pragma once
#include <Values/CharacterSheet.h>
#include <optional>

namespace Coop
{
struct ProgressStamp
{
    uint64_t events{}, skillUses{};
    bool operator==(const ProgressStamp&) const = default;
};

struct ShoutLists
{
    std::vector<uint32_t> party, character, learnedWords;
};

struct TalentChanges
{
    std::vector<uint32_t> removePerks;
    std::map<uint32_t, uint8_t> setPerks;
    std::vector<uint32_t> removeSpells, addSpells;
    std::vector<uint32_t> lockWords, unlockWords;
};

struct KnowledgeChanges
{
    // An empty entry clears both discoveries and uses.
    std::map<uint32_t, IngredientKnowledge> ingredients;
    std::vector<uint32_t> forgetEnchantments, learnEnchantments;
    std::map<uint32_t, BookKnowledge> books;
};

struct PersonalCondition
{
    std::array<float, 3> damage{};
    bool firstPerson{};
};

namespace Personal
{
struct UpdateTicks
{
    uint32_t due{}, interval{};
    bool once{};
};

// Slots 0 and 1 are the held spells, 2 is the selected shout or power. Zero clears the slot.
struct Selection
{
    uint32_t slot{}, form{};
    bool operator==(const Selection&) const = default;
};

struct SpellEffect
{
    uint32_t archetype{}, castType{}, delivery{};
};
enum class EffectStep : uint8_t { Validate, Dispel, Recast, Timers };
struct Restore
{
    std::array<EffectStep, 4> effects{};
    std::vector<Selection> selections;
    std::vector<Favorite> favorites;
    std::vector<uint32_t> casts;
    std::map<uint32_t, std::map<uint8_t, float>> elapsed; // spell -> effect index -> seconds
};

struct Adjustments
{
    std::array<float, 3> damage{};
    std::optional<bool> firstPerson;
};

} // namespace Personal

enum class ProgressMenu : uint8_t
{
    Inventory, Favorites, Crafting, Gift, Barter, Container, Race, Magic, Book, Training, Stats
};
struct MenuSignals
{
    bool bag{}, progress{};
    [[nodiscard]] static MenuSignals Closed(ProgressMenu aMenu);
};
} // namespace Coop
