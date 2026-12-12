#pragma once
#include <Values/StackKey.h>
#include <Values/Tints.h>
#include <array>
#include <map>
#include <vector>

namespace Coop
{
using SkillExperience = std::array<float, 18>;
using SkillUpdates = std::map<uint8_t, float>; // Zero-based Skill index and current XP, never a gain to replay.

struct Skill
{
    float level{}, experience{}, threshold{};
    uint32_t legendary{};
    template <class T> void Fields(T& a) noexcept
    {
        a(level, experience, threshold, legendary);
    }
    bool operator==(const Skill&) const = default;
};

struct IngredientKnowledge
{
    uint16_t effects{}, uses{};
    template <class T> void Fields(T& a) noexcept
    {
        a(effects, uses);
    }
    bool operator==(const IngredientKnowledge&) const = default;
};

// Reading at the skill cap can leave a lesson available (TESObjectBOOK::Read).
struct BookKnowledge
{
    bool read{}, teachesSkill{};
    template <class T> void Fields(T& a) noexcept
    {
        a(read, teachesSkill);
    }
    bool operator==(const BookKnowledge&) const = default;
};

struct Favorite
{
    StackKey stack;
    int8_t key{-1};
    template <class T> void Fields(T& a) noexcept
    {
        a(stack, Wire::As<uint8_t>(key));
    }
    bool operator==(const Favorite&) const = default;
};

struct TimedEffect
{
    uint32_t spell{};
    uint8_t index{};
    float elapsed{}, duration{};
    template <class T> void Fields(T& a) noexcept
    {
        a(spell, index, elapsed, duration);
    }
    bool operator==(const TimedEffect&) const = default;
};

inline constexpr uint32_t kMiscStats = 0, kMagicFavorites = 109, kPlayerControls = 110;
inline constexpr uint32_t kMaxPersonalGlobalBytes = 1U << 20;
inline constexpr uint32_t kMaxPersonalCounters = 256;

inline constexpr uint32_t kMaxPersonalQuests = 16, kMaxScriptFields = 64;

enum class FieldKind : uint8_t
{
    Boolean,
    Integer,
    Float,
    ElapsedDays,
    Race
};

struct ScriptField
{
    std::string script, name;
    FieldKind kind{};
    uint32_t bits{};
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::Blob(script, 128), Wire::Blob(name, 128), kind, bits);
    }
    bool operator==(const ScriptField&) const = default;
};

// Ticks left for a single delivery, interval for a repeating update. Zero means no registration.
struct ScriptTimer
{
    uint32_t ticks{};
    bool once{};
    template <class T> void Fields(T& a) noexcept
    {
        a(ticks, once);
    }
    bool operator==(const ScriptTimer&) const = default;
};

struct PersonalQuest
{
    std::vector<ScriptField> fields;
    bool clocksKnown{};
    ScriptTimer real, game;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::List(fields, kMaxScriptFields), clocksKnown, real, game);
    }
    bool operator==(const PersonalQuest&) const = default;
};

using QuestStates = std::map<uint32_t, PersonalQuest>;

// Keep repeated keys visible to the receiver. A map would silently overwrite the first edit.
struct QuestUpdate
{
    uint32_t quest{};
    std::vector<ScriptField> fields;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::Bits<32>(quest), Wire::List(fields, kMaxScriptFields, [](auto& row, ScriptField& field) {
              row(Wire::Blob(field.script, 128), Wire::Blob(field.name, 128), Wire::Bits<8>(field.kind),
                  Wire::Bits<32>(field.bits));
          }));
    }
    bool operator==(const QuestUpdate&) const = default;
};

using ScriptUpdates = std::vector<QuestUpdate>;

// These clocks run only while the character is playing. File time and party time never age them.
struct PersonalState
{
    std::vector<Favorite> favorites;
    std::map<uint32_t, std::string> globals;
    std::array<float, 3> damage{};
    std::vector<TimedEffect> effects;
    std::map<uint32_t, float> cooldowns;
    uint32_t training{};
    bool firstPerson{};
    uint32_t leftSpell{}, rightSpell{}, voice{};
    QuestStates scripts;
    std::map<uint32_t, float> counters; // Personal GLOB records, separate from save block types.
    template <class T> void Fields(T& a) noexcept
    {
        const auto global = [](auto& archive, uint32_t& id, std::string& data) {
            archive(id, Wire::Blob(data, kMaxPersonalGlobalBytes));
        };
        a(Wire::List(favorites, 65535), Wire::List(globals, 3, global), damage, Wire::List(effects, 65535),
          Wire::List(cooldowns, 65535), training, firstPerson, leftSpell, rightSpell, voice,
          Wire::List(counters, kMaxPersonalCounters), Wire::List(scripts, kMaxPersonalQuests));
    }
    bool operator==(const PersonalState&) const = default;
};

// Identity, bag, reward cursor and location have separate owners. Form numbers here are from
// the checked plugin order. Created objects travel by their values in the bag.
struct CharacterSheet
{
    std::string name;
    uint16_t level{1};
    std::string base;
    std::vector<Tints::Entry> tints;
    float weight{50};
    float experience{}, threshold{};
    std::array<Skill, 18> skills{};
    uint8_t perkPoints{};
    std::map<uint32_t, uint8_t> perks;
    std::vector<uint32_t> spells;
    std::vector<uint32_t> words; // Personal unlocks. The destination supplies the learned words.
    std::map<uint8_t, float> values, permanent;
    std::map<uint32_t, IngredientKnowledge> ingredients;
    std::vector<uint32_t> enchantments;
    std::map<uint32_t, BookKnowledge> books;
    PersonalState personal;

    template <class T> void Fields(T& a) noexcept
    {
        a(name, level, Wire::Blob(base, 1U << 20), Wire::List(tints, 256), weight, experience, threshold, skills,
          perkPoints, Wire::List(perks, 65535), Wire::List(spells, 65535), Wire::List(words, 65535),
          Wire::List(values, 255), Wire::List(permanent, 255), Wire::List(ingredients, 65535),
          Wire::List(enchantments, 65535), Wire::List(books, 65535), personal);
    }
    bool operator==(const CharacterSheet&) const = default;
};
} // namespace Coop
