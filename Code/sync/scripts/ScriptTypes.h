#pragma once
#include <Values/PlayerStat.h>
#include <Values/ScriptActions.h>
#include <Values/ScriptPlacement.h>
#include <Values/StackKey.h>
#include <Values/Weather.h>
#include <Values/WorldCommand.h>
#include <array>
#include <atomic>
#include <core/ActorTypes.h>
#include <core/ReferenceTypes.h>
#include <cstddef>
#include <dialogue/DialogueTypes.h>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <party/RewardTypes.h>
#include <scripts/BodyTypes.h>
#include <span>
#include <string_view>
#include <vector>
#include <world/ObjectTypes.h>

namespace Coop
{
struct WaitingStack
{
    uint32_t number{};
    uintptr_t instance{}, vm{};
    bool operator==(const WaitingStack&) const = default;
};

inline constexpr std::size_t kMaxPlacements = 32, kMaxStatCalls = 32;

enum class ScriptPost : uint8_t
{
    Queued,
    Refused,
    Replaced
};

struct StatNative
{
    StatKind kind;
    const char* name;
};
inline constexpr std::array kStatNatives{StatNative{StatKind::Query, "QueryStat"},
                                         StatNative{StatKind::Increment, "IncrementStat"},
                                         StatNative{StatKind::Achievement, "AddAchievement"}};

struct StatCompletion
{
    int32_t value{};
    std::atomic_bool done;
};

struct CreatedReference
{
    ObjectAddress address;
    bool actor{}, isStatic{};
};

struct LocalPlacement
{
    std::optional<ActorKey> actor;
    ObjectAddress object;
    bool operator==(const LocalPlacement&) const = default;
};

struct ScriptObjects
{
    std::function<ObjectId(ObjectAddress)> identify;
    std::function<std::optional<ObjectAddress>(ObjectId)> here;
    std::function<void(ObjectId)> disable;
    std::function<void(ObjectAddress)> discarded;
};

// The line's player and character also identify the doer of an ordinary event.
// A story can address one person without spending only that person's gold.
struct ScriptCause
{
    WorldId world{};
    LineCause line;
    int32_t stage{-1};
    bool personal{}, timer{};
    std::optional<PlayerId> departed; // Retain the seller's identity without addressing a replacement body.
    bool quiet{};
    bool story{}, setup{};
    bool untracked{}; // No query observed for this stack, e.g. it was restored from the host's save.
    StatKind guestStat{}; // Only the guest's own queued static call.
    bool awaitingKiller{}; // From SendEvent until the query supplies the death's argument.
    uint32_t copyForm{};   // The doer's local reference in this query. No engine pointer survives a wait.
};

struct ScriptMember
{
    PlayerId player{};
    ActorLife body{};
    std::optional<ActorKey> copy;
    uint32_t handle{};
    bool alive{true};
    bool travelling{};
    std::shared_ptr<const std::map<uint32_t, float>> counters;
    bool operator==(const ScriptMember&) const = default;
};

// Only the bag is borrowed during frame publication.
struct ScriptProfile
{
    PlayerId player{};
    ActorLife body{};
    const Bag& bag;
    bool alive{true};
    bool travelling{};
    std::shared_ptr<const std::map<uint32_t, float>> counters;
};

struct ScriptBalances
{
    uint64_t version{};
    int64_t gold{};
    std::map<ItemId, int64_t> spendable;
    std::map<PlayerId, std::map<ItemId, int64_t>> bags;
};

// Only resolvable bodies appear. An empty distance means there is no common frame of reference.
struct ScriptRange
{
    PlayerId player{};
    std::optional<float> squared;
};

struct ScriptView
{
    WorldId world{};
    PlayerId local{}, host{};
    std::vector<ScriptMember> party;
    std::shared_ptr<const ScriptBalances> balances;
    std::map<uint32_t, ActorLife> targets;
    [[nodiscard]] const ScriptMember* Member(PlayerId aPlayer) const;
    [[nodiscard]] bool DeliverEquipment(uint32_t aWearer) const;
    [[nodiscard]] const ScriptMember* Directed(const ScriptCause& aCause, std::span<const ScriptRange> aRanges) const;
};

enum class UpdateEvent : uint8_t
{
    None,
    RealTime,
    GameTime
};
enum class Registration : uint8_t
{
    None,
    Once,
    Repeat,
    Stop
};
struct TimerChange
{
    UpdateEvent event{};
    Registration action{};
};

struct ScriptEvent
{
    uint64_t handle{};
    std::string_view name;
    bool fromPlugin{};
    [[nodiscard]] bool PersonalFrame() const;
    [[nodiscard]] static bool Plugin(uintptr_t aSender, uintptr_t aBegin, uintptr_t aEnd);
};

enum class NativeTask : uint8_t
{
    Other,
    Player,
    Alias,
    Story,
    Count,
    Remove,
    Add,
    Barter,
    Inventory,
    Training,
    Gift,
    Bribe,
    Cast,
    FineCheck,
    Distance,
    Sight,
    Interior,
    Location,
    CurrentLocation,
    ParentCell,
    WorldSpace,
    Dress
};

// Skyrim.esm. Add-on quests are identified by their installed records.
inline constexpr uint32_t kVampireQuest = 0xeafd5, kWerewolfQuest = 0x2ba16;

// Only the installed alias definition counts. Never infer ownership from a runtime fill.
struct ScriptQuest
{
    std::string_view editorId;
    bool playerOnly{}, staged{}, journal{};
};

struct ScriptDefinition
{
    bool staged{}, objectives{}, typed{}, dialogue{}, scenes{};
    uint32_t startEvent{UINT32_MAX}, aliases{};
    [[nodiscard]] bool Journal() const;
    [[nodiscard]] bool InspectAlias() const;
    [[nodiscard]] ScriptQuest Record(std::string_view aId, uint32_t aForcedReference) const;
    [[nodiscard]] static bool OriginalRace(std::string_view aName);
};

struct BodySignature
{
    uint32_t parameters{};
    bool states{}, result{}, indirect{};
    [[nodiscard]] std::optional<BodyDrop> Problem() const;
};

// Names are borrowed only for the synchronous script call.
struct ScriptMethod
{
    std::string_view type, name;
    [[nodiscard]] bool Equipment() const;
    [[nodiscard]] bool Helper() const;
};

struct ShapeChange
{
    ActorLife owner{};
    uint32_t form{}, original{};
    [[nodiscard]] uint32_t Race(ActorLife aOwner, uint32_t aBeast, uint32_t aCurrent, uint32_t aRequested);
};

struct NativeKind
{
    [[nodiscard]] static bool InImage(uintptr_t aAddress, uintptr_t aBegin, uintptr_t aEnd)
    {
        return aBegin && aAddress >= aBegin && aAddress < aEnd;
    }
    NativeKind() = default;
    NativeKind(std::string_view aType, std::string_view aName);
    NativeTask task{};
    StatKind stat{};
    TimerChange timer;
    std::optional<WeatherAction> weather;
    bool utility{}, gold{};
    uint8_t target{};
    Award award{};
    bool method{}, stage{}, relationship{};
    bool disable{}, race{};
};

struct ScriptGrant
{
    StoryReward reward;
    PlayerId only{};
    ActorLife body{};
};

struct AwardPlan
{
    bool runNative{true};
    std::optional<ScriptGrant> grant;
};

struct RewardSource
{
    uint32_t self{};
    bool equipment{}, body{};
    std::string_view script, function; // Borrowed from the calling frame for this decision only.
    bool questFragment{}; // Quest, alias, dialogue info or scene.
};

struct NativeCall
{
    NativeKind kind;
    uint32_t self{}, form{};
    uint32_t destination{};
    WatchedItem watch;
    uint32_t target{};
    bool overrideWeather{}, accelerate{};
    std::optional<RewardSource> origin;
    bool preventRemoval{};
    bool bodyQuest{};
    bool teammate{}, forceInventory{};
};

struct NativePlan
{
    NativeTask task{};
    ScriptCause cause;
    std::optional<int32_t> answer;
    std::optional<WeatherSpell> weather;
    bool debit{}, remote{}, suppress{}, open{}, targetPlayer{};
    std::optional<ScriptAction> items;
    uint32_t rankPlayer{}, rankOther{};
    uint32_t itemPlayer{}; // Substitute PlayerRef for this retired receiver only when staging a shared job.
    // A personal hand-in earmarks the next gold payment on this VM stack for its seller.
    std::optional<PlayerId> nextSeller;
};

struct ScriptInvocation
{
    ScriptInvocation(std::shared_ptr<const ScriptView> aView, ScriptCause aCause, PlayerId aSeller = {},
                     bool aBodyQuest = false);
    std::shared_ptr<const ScriptView> view;
    ScriptCause cause;
    PlayerId seller{};
    bool bodyQuest{};
    [[nodiscard]] std::optional<BodyDrop> CheckActor(uint32_t aActor);
    [[nodiscard]] NativePlan Plan(const NativeCall& aCall, std::span<const ScriptRange> aPlayers = {}) const;
    [[nodiscard]] std::optional<ScriptPlace> Place(uint32_t aSelf, ScriptPlacement aWhat, uint64_t aZone = 0) const;
    [[nodiscard]] std::optional<NpcMove> MoveCopy(const ActorKey& aCopy, uint32_t aMarker,
                                                 std::array<float, 3> aOffset, bool aRotate,
                                                 std::optional<ActorKey> aTarget = {}) const;
    [[nodiscard]] AwardPlan PlanAward(RewardSource aSource, StoryReward aReward) const;
};

// The engine resolves the job handles at run time. Only AddItem has no source.
struct ScriptItemRun
{
    ItemId item{};
    uint32_t count{};
    std::optional<uint32_t> source;
    uint32_t destination{};
};

struct DelayedScript
{
    uint32_t stack{};
    ScriptCause cause;
    bool debit{};
    WatchedItem watch;
    bool targetPlayer{};
    std::optional<ScriptAction> items;
    bool playerMove{};
};
} // namespace Coop
