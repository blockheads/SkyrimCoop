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

// An item dropped or created while the party plays has no shared form, only its drop's action.
[[nodiscard]] constexpr bool NamesDrop(ObjectId aTarget)
{
    return !aTarget.form && aTarget.birth != ActionId{};
}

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

// What the journal, the HUD and alias names say for a role: its character's base, its item's base or its place.
struct QuestName
{
    uint32_t slot{}, form{};
    template <class T> void Fields(T& a) noexcept
    {
        a(slot, form);
    }
    bool operator==(const QuestName&) const = default;
};

// A number in that text, as the quest last stored it. The live global can already differ.
struct QuestCount
{
    uint32_t global{};
    float value{};
    template <class T> void Fields(T& a) noexcept
    {
        a(global, value);
    }
    bool operator==(const QuestCount&) const = default;
};

// Each start of a quest has its own. An old entry in the journal keeps the words of its start.
struct QuestText
{
    uint32_t instance{};
    std::vector<QuestName> names;
    std::vector<QuestCount> counts;
    template <class T> void Fields(T& a) noexcept
    {
        a(instance, Wire::List(names, 4096), Wire::List(counts, 4096));
    }
    bool operator==(const QuestText&) const = default;
};

struct QuestRecord
{
    uint32_t form{};
    uint16_t flags{}, stage{};
    std::vector<uint16_t> done;
    std::vector<ObjectiveState> objectives;
    std::vector<QuestRole> roles;
    QuestText text;
    template <class T> void Fields(T& a) noexcept
    {
        a(form, flags, stage, Wire::List(done, 4096), Wire::List(objectives, 4096), Wire::List(roles, 4096), text);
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
    std::vector<JournalNotice> history; // Oldest first, quiet catch-up only.
    template <class T> void Fields(T& a) noexcept
    {
        a(snapshot, Wire::List(records, 65535), Wire::List(notices, 65535), Wire::List(history, 65535));
    }
    bool operator==(const JournalPage&) const = default;
};

} // namespace Coop
