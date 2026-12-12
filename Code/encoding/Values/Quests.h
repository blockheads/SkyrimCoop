#pragma once
#include <Values/WorldObject.h>
#include <Wire/Archive.h>
#include <vector>

namespace Coop
{
struct ObjectiveState
{
    uint16_t index{};
    uint8_t state{};
    template <class T> void Fields(T& a) noexcept
    {
        a(index, state);
    }
    bool operator==(const ObjectiveState&) const = default;
};

enum class RoleKind : uint8_t
{
    Reference,
    Location,
    Actor,
    Unshared
};

// A reference can be placed (with a cell to load it from), a shared creation or empty.
// Unshared leaves the role alone. A local FF number never identifies another game's copy.
struct QuestRole
{
    uint32_t slot{};
    RoleKind kind{};
    ObjectId target{};
    ActorLife actor{};
    uint32_t cell{};
    int16_t x{}, y{};
    template <class T> void Fields(T& a) noexcept
    {
        a(slot, kind, target, actor, cell, Wire::As<uint16_t>(x), Wire::As<uint16_t>(y));
    }
    bool operator==(const QuestRole&) const = default;
};

struct QuestRecord
{
    uint32_t form{};
    uint16_t flags{}, stage{};
    std::vector<uint16_t> done;
    std::vector<ObjectiveState> objectives;
    std::vector<QuestRole> roles;
    template <class T> void Fields(T& a) noexcept
    {
        a(form, flags, stage, Wire::List(done, 4096), Wire::List(objectives, 4096), Wire::List(roles, 4096));
    }
    bool operator==(const QuestRecord&) const = default;
};

// The actual log entry selected by Skyrim (including repeats), or a transition of a displayed objective.
struct JournalNotice
{
    uint32_t quest{};
    uint16_t index{};
    uint8_t value{};
    bool objective{};
    template <class T> void Fields(T& a) noexcept
    {
        a(quest, index, value, objective);
    }
    bool operator==(const JournalNotice&) const = default;
};

struct JournalPage
{
    bool snapshot{};
    std::vector<QuestRecord> records;
    std::vector<JournalNotice> notices;
    template <class T> void Fields(T& a) noexcept
    {
        a(snapshot, Wire::List(records, 65535), Wire::List(notices, 65535));
    }
    bool operator==(const JournalPage&) const = default;
};

enum class StoryKind : uint8_t
{
    Empty,
    Player,
    Reference,
    Form,
    Number
};

struct StoryMember
{
    StoryKind kind{};
    uint32_t value{};
    template <class T> void Fields(T& a) noexcept
    {
        a(kind, value);
    }
    bool operator==(const StoryMember&) const = default;
};

// Only owner deeds travel upstream. The registered schema, character, quest and outcome belong to the host.
struct StoryDeed
{
    ActorLife player{};
    uint32_t type{};
    std::vector<StoryMember> members;
    template <class T> void Fields(T& a) noexcept
    {
        a(player, type, Wire::List(members, 6));
    }
    bool operator==(const StoryDeed&) const = default;
};
} // namespace Coop
