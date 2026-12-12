#pragma once
#include <Values/WorldSave.h>
#include <join/InstallTypes.h>

namespace Coop
{
struct CharacterLabel
{
    CharacterId id{};
    std::string name;
    uint16_t level{};
    bool operator==(const CharacterLabel&) const = default;
    template <class T> void Fields(T& a) noexcept
    {
        a(id, name, level);
    }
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
};

struct Catalogue
{
    WorldId world{};
    StoryId story{};
    std::vector<CharacterLabel> records;
    template <class T> void Fields(T& a) noexcept
    {
        a(world, story, Wire::List(records, 256));
    }
};

enum class CharacterSourceRow : uint8_t
{
    Host,
    Local,
    Current,
    Created
};
struct PickRow
{
    CharacterLabel shown;
    CharacterSourceRow source{};
    bool operator==(const PickRow&) const = default;
};
} // namespace Coop
