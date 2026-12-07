#pragma once

#include <Wire/Archive.h>

#include <Structs/GameId.h>
#include <Structs/Inventory.h>
#include <Structs/PlayerKnowledge.h>
#include <Structs/PlayerOwnState.h>
#include <Structs/Recipe.h>
#include <Structs/Tints.h>

#include <array>
#include <map>
#include <string>
#include <vector>

/**
 * @brief A player's character as the host's save keeps it (docs/design/join-flow.md, "The character record"): the
 * engine's own data where it keeps the character apart from the world.
 */
struct PlayerRecord
{
    static constexpr size_t kSkillCount = 18; // ActorValue 6 (OneHanded) to 23 (Enchanting)

    // One skill as PlayerSkills keeps it.
    struct Skill
    {
        float Level{};
        float Experience{};
        float Threshold{}; // experience to its next level
        uint32_t Legendary{};
        bool operator==(const Skill&) const = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Level, Experience, Threshold, Legendary); }
    };

    struct Perk
    {
        GameId Id{};
        uint8_t Rank{1};
        bool operator==(const Perk&) const = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Rank); }
    };

    struct Value
    {
        uint8_t Index{}; // ActorValue
        float Base{};
        bool operator==(const Value&) const = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Index, Base); }
    };

    // A world's stack it wore (a party stack, a quest object, a key): its base and name, worn again after a join.
    struct Worn
    {
        GameId Base{};
        std::string Name;
        bool Left{}; // in the left hand
        bool operator==(const Worn&) const = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Base, Name, Left); }
    };

    // Its player's account, "steam:<SteamID64>" or "id:<16 hex digits>" (JoinService::PlayerKey).
    std::string Account;
    std::string Name;
    uint16_t Level{1};

    // The player base's save data (FormState of 0x7) for BaseFlags: name, race, sex, face, level, base spells, shouts.
    std::string Base;
    uint32_t BaseFlags{};
    Tints FaceTints{};
    float Weight{50.f}; // TESNPC weight, 0 to 100: saved with the actor (Actor::SaveGame 37649), not in Base

    float LevelExperience{};
    float LevelThreshold{};
    std::array<Skill, kSkillCount> Skills{};
    uint8_t PerkPoints{};
    std::vector<Perk> Perks;
    std::vector<GameId> Spells; // added to the player, beyond its base's
    std::vector<Value> Values;  // base actor values; DragonSouls (133) its current value, each player's own

    Inventory Items{}; // its own (PartyItems::OwnItem), with what is worn and held; gold is an item

    // A blob per mod adapter, by name ("racemenu").
    std::map<std::string, std::string> Extras;

    // Where the host's game last showed this character (none: the host's save has no place for it).
    GameId Cell{};
    GameId WorldSpace{};
    std::array<float, 3> Position{};

    // The words of power this player has unlocked: its own, bought with its souls (docs/design/dragonborn.md). A record
    // an older build saved has none.
    std::vector<GameId> Words;
    // Own permanent totals (base + permanent modifier), excluding temporary effects and damage.
    std::vector<Value> PermanentValues;
    PlayerKnowledge Knowledge;
    // The recipes of its player-made potions and poisons (Items' recipe ids), for its game to make them again.
    std::vector<Recipe> Recipes;
    // What its save would keep of it beside the character: favorites, damage, effects, cooldowns (none: an older record).
    PlayerOwnState Own;
    // Who it is, made once when it first joins (none: an older record), and the host's world it last played in
    // (JoinService::WorldId): docs/re/systems/save-game.md, "As built".
    uint64_t CharacterId{};
    std::string LastWorld;
    std::vector<Worn> WornParty;

    bool operator==(const PlayerRecord&) const noexcept = default;
    // Read with a co-save's version (Wire::Read): its stacks' owners from version 4. The fields from Words on are each
    // absent from a record an older build wrote.
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        const auto cExtra = [](auto& aExtraArchive, std::string& aName, std::string& aData) { aExtraArchive(aName, Wire::Blob(aData, 0xFFFFFF)); };
        aArchive(Account, Name, Level, Base, BaseFlags, FaceTints, Weight, LevelExperience, LevelThreshold, Skills, PerkPoints, Wire::List(Perks, 0xFFFF),
                 Wire::List(Spells, 0xFFFF), Wire::List(Values, 0xFF), Items, Wire::List(Extras, 0xFF, cExtra), Cell, WorldSpace, Position,
                 Wire::Tail(Wire::List(Words, 0xFFFF)), Wire::Tail(Wire::List(PermanentValues, 0xFF)), Wire::Tail(Knowledge),
                 Wire::Tail(Wire::List(Recipes, 0xFFFF)), Wire::Tail(Own), Wire::Tail(CharacterId), Wire::Tail(LastWorld), Wire::Tail(Wire::List(WornParty, 0xFF)));
    }
};
