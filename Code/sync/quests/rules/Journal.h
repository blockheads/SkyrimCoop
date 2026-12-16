#pragma once
#include <quests/QuestTypes.h>
#include <span>
#include <set>
#include <copy/CopyTypes.h>
#include <core/ReferenceTypes.h>

namespace Coop
{
enum class StageAction : uint8_t
{
    Vanilla,
    Observe,
    Withhold
};
[[nodiscard]] StageAction DecideStage(bool aHost, bool aShared, bool aReplay);

enum class JournalCopy : uint8_t
{
    None,
    State,
    WithLog
};
[[nodiscard]] JournalCopy CatchUp(const QuestRecord& aQuest, uint64_t aChanged, uint64_t aSaved);

// A live quest can start, write its journal and stop between two samples.
[[nodiscard]] JournalStart BeginJournal(uint16_t aBefore, uint16_t aAfter, bool aLiveEntry);
[[nodiscard]] bool ValidQuest(const QuestRecord& aRecord);
[[nodiscard]] bool ValidJournal(const JournalPage& aPage);
[[nodiscard]] uint8_t ObjectiveIn(const QuestRecord& aRecord, uint16_t aIndex);
[[nodiscard]] std::vector<JournalNotice> MissingEntries(std::span<const JournalNotice> aHere,
                                                         std::span<const JournalNotice> aHistory);
[[nodiscard]] QuestRole NameRole(QuestRole aRole, ActorLife aActor, ObjectId aObject);

[[nodiscard]] FinishNotice FinishJournal(uint16_t aNow, uint16_t aAfter, bool aSnapshot);

struct AliasTracking
{
    bool watch{}, name{};
};
enum class QuestEdit : uint8_t { Ignore, Baseline, Remember, Publish };
[[nodiscard]] std::optional<uint64_t> CheckDynamicRoles(uint64_t aNow, uint64_t aNext, bool aJoining);
[[nodiscard]] AliasTracking TrackRole(const QuestRole& aRole);
[[nodiscard]] QuestEdit RecordQuest(const QuestRecord* apPrevious, const QuestRecord& aNext, bool aNotice,
                                     bool aInitial, bool aTouched);
[[nodiscard]] bool SharedJournal(std::optional<bool> aPersonal);
[[nodiscard]] bool SubstituteRole(bool aHost);
[[nodiscard]] std::optional<RoleAddress> ReadRole(bool aShared, bool aStopped, const RoleAddress* apRole);
[[nodiscard]] bool AcceptJournal(bool aHost, bool aInstalled, const JournalPage& aPage);

struct AliasPromotion
{
    uint32_t owner{};
    std::set<uint32_t> quests;
};
struct AliasChange
{
    RoleAddress address;
    bool retry{}, promote{};
};

enum class AliasLookup : uint8_t { Skip, Missing, Object, Locate };
struct AliasPlan
{
    AliasLookup step{};
    RoleTarget target;
};

[[nodiscard]] AliasPlan LookupRole(const QuestRole& aRole, ActorLife aLocal, const Representation* apActor);
[[nodiscard]] AliasChange ShowRole(const QuestRole& aRole, const std::optional<LocatedRole>& aTarget);
[[nodiscard]] AliasPromotion HoldAlias(const AliasPromotion* apPrevious, uint32_t aQuest);
[[nodiscard]] bool ReleaseAlias(const AliasPromotion& aPromotion);
[[nodiscard]] bool UpdateAliases(bool aRetry, const ShownRoles& aShown, const ShownRoles& aPrevious);
[[nodiscard]] bool RetryAliases(bool aRetry, std::span<const QuestRole> aRoles);

struct PageOpening
{
    JournalStart start;
    bool stopped{};
};
[[nodiscard]] std::optional<PageOpening> OpenJournal(bool aShared, std::optional<uint16_t> aBefore,
                                                        uint16_t aFlags, bool aLive);
[[nodiscard]] bool JournalOpened(const std::set<uint32_t>& aOpened, uint32_t aQuest);
[[nodiscard]] std::optional<FinishNotice> RestoreJournal(std::optional<uint16_t> aNow, uint16_t aFlags, bool aSnapshot);
struct AliasRetries
{
    std::set<uint32_t> superseded;
    std::optional<uint64_t> next;
};
using WaitingRoles = std::map<uint32_t, std::vector<QuestRole>>;
[[nodiscard]] AliasRetries CheckAliases(const WaitingRoles& aWaiting, std::span<const JournalPage> aPages,
                                        uint64_t aNow, uint64_t aNext);
[[nodiscard]] std::span<const QuestRole> RetryRoles(bool aShared, std::span<const QuestRole> aRoles);

} // namespace Coop
