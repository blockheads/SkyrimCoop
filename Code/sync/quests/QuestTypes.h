#pragma once
#include <Values/Quests.h>
#include <Values/StoryEvent.h>
#include <array>
#include <core/ActorTypes.h>
#include <map>
#include <optional>

namespace Coop
{
inline constexpr uint16_t kQuestRunning = 1, kQuestComplete = 2, kQuestFailed = 0x40, kQuestStarting = 0x80;
inline constexpr uint16_t kQuestShown = 0x20; // The start notice was shown, distinct from tracking.
inline constexpr uint16_t kQuestStarted = kQuestRunning | kQuestStarting;
inline constexpr uint16_t kStoryFlags = kQuestStarted | kQuestComplete | kQuestFailed | kQuestShown;

// A save can predate the first scan. Only untouched quests start at the baseline.
inline constexpr uint64_t kNoJournalRevision = 0;
inline constexpr uint64_t kJournalBaseline = 1;

struct JournalStart
{
    uint16_t flags{};
    bool dialogue{};
};

enum class FinishNotice : uint8_t
{
    None,
    Complete,
    Fail
};

// Values of BGSStoryEventMember::type.
enum class StoryField : uint8_t
{
    Handle,
    Form,
    Location,
    Integer,
    Keyword
};

enum class StorySource : uint8_t
{
    Ordinary,
    Arrival,
    Kill,
    QuestStart
};

struct StorySchema
{
    uint32_t type{};
    StorySource source{};
    std::vector<StoryField> fields;
    [[nodiscard]] bool Forwardable() const;
};

struct ObservedStory
{
    StorySchema schema;
    std::array<uint32_t, 6> values{}; // handles, stable form numbers and integers
};

struct StoryReference
{
    uint32_t form{};
    bool actor{};
};

using StoryBuffer = std::array<uint64_t, 6>;

struct StoryVisit
{
    uint32_t id{};
    StorySource source{};
    uint32_t character{}, location{}; // local handle and destination form
};

// Local presentation only. A handle is never sent to another process.
struct RoleAddress
{
    uint32_t handle{}, location{};
    bool operator==(const RoleAddress&) const = default;
};

using ShownRoles = std::map<uint32_t, RoleAddress>;

struct LocatedRole
{
    RoleAddress address;
    bool promoted{};
};

struct RoleTarget
{
    QuestRole role;
    std::optional<ActorKey> copy;
    uint32_t form{}, handle{}; // Local address of a shared object.
};

enum class ObjectiveWrite : uint8_t { Keep, Notify, Direct };
struct JournalObjective
{
    uint8_t wanted{};
    [[nodiscard]] ObjectiveWrite Restore(uint8_t aState, bool aSnapshot, bool aTried = false) const;
};
} // namespace Coop
