#pragma once
#include <Values/WorldSave.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Coop
{
struct CharacterLabel
{
    CharacterId id{};
    std::string name;
    uint16_t level{};
    template <class T> void Fields(T& a) noexcept
    {
        a(id, name, level);
    }
    bool operator==(const CharacterLabel&) const = default;
};

// An import has no account, body, life or reward cursor. Only the host can assign these.
struct Import
{
    StoryId from{};
    Bag bag;
    CharacterSheet sheet;
    template <class T> void Fields(T& a) noexcept
    {
        a(from, Wire::List(bag, 65536), sheet);
    }
    bool operator==(const Import&) const = default;
};

struct Selection
{
    WorldId offered{};
    CharacterLabel shown;
    std::optional<Import> carried;
    template <class T> void Fields(T& a) noexcept
    {
        a(offered, shown, carried);
    }
    bool operator==(const Selection&) const = default;
};

struct Catalogue
{
    static constexpr uint32_t kMaxRecords = 256;
    WorldId world{};
    StoryId story{};
    std::vector<CharacterLabel> records;
    template <class T> void Fields(T& a) noexcept
    {
        a(world, story, Wire::List(records, kMaxRecords));
    }
    bool operator==(const Catalogue&) const = default;
};
} // namespace Coop
