#pragma once
#include <join/AdmissionTypes.h>
#include <join/SaveTypes.h>
#include <optional>
#include <set>
#include <span>

namespace Coop
{
[[nodiscard]] bool ValidCharacter(const Character& aCharacter);
[[nodiscard]] std::optional<Character> ResolveCharacter(const Character& aCurrent, const Character* apSaved,
                                                        StoryId aWorld, std::span<const Gift> aRewards,
                                                        CharacterSource aSource);
void RetainKeys(Bag& aBag, const Bag* apSaved, std::span<const Gift> aReceived, std::set<ItemId> aKeys);
[[nodiscard]] bool Expired(uint64_t aRequested, uint64_t aNow);
[[nodiscard]] SaveStep DecideSave(SaveBoundary aBoundary, uint64_t aRequested, uint64_t aNow);
[[nodiscard]] LoadStep ResolveLoad(LoadResult aPhase, LoadResult aReport);
[[nodiscard]] bool ValidSave(const WorldSave& aSave);
[[nodiscard]] WorldSave ForGuest(const WorldSave& aWorld, const Character& aCharacter, SaveKey aKey);
[[nodiscard]] bool MatchesGuest(const WorldSave& aSave, SaveKey aKey, ActorLife aBody,
                                const std::optional<GuestChoice>& aChoice);
[[nodiscard]] bool MatchesPickup(SaveKey aKey, const FilePickup& aFiles, const std::string& aSection);
enum class EntryStep : uint8_t
{
    Ignore,
    Advance,
    Discard
};
enum class ReplyStep : uint8_t
{
    Ignore,
    BeginTransfer,
    RetryFull,
    Loading,
    Reject,
    Admit
};
struct ReplyDecision
{
    ReplyStep step{};
    std::optional<EntryPhase> refusal;
    bool operator==(const ReplyDecision&) const = default;
};
[[nodiscard]] EntryStep DecideEntry(WorldId aWorld, const EntryStatus& aCurrent, const EntryStatus& aNotice);
[[nodiscard]] bool InstallingEntry(EntryPhase aPhase, LoadResult aLoad) noexcept;
[[nodiscard]] bool ReportLoading(EntryPhase aPhase, LoadResult aLoad, std::optional<uint64_t> aLast,
                                 uint64_t aNow) noexcept;
[[nodiscard]] ReplyDecision DecideReply(const EntryStatus& aStatus, VisitPath aPath, size_t aSent, size_t aSize,
                                        bool aHasBase, const EntryStatus& aReply);
} // namespace Coop
