#pragma once
#include <join/SaveTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] bool ValidCharacter(const Character& aCharacter);
[[nodiscard]] std::optional<Character> ResolveCharacter(const Character& aCurrent, const Character* apSaved,
                                                        StoryId aWorld, std::span<const Gift> aRewards,
                                                        CharacterSource aSource);
[[nodiscard]] bool Expired(uint64_t aRequested, uint64_t aNow);
[[nodiscard]] SaveStep DecideSave(SaveBoundary aBoundary, uint64_t aRequested, uint64_t aNow);
[[nodiscard]] LoadStep ResolveLoad(LoadResult aPhase, LoadResult aReport);
[[nodiscard]] bool ValidSave(const WorldSave& aSave);
[[nodiscard]] WorldSave ForGuest(const WorldSave& aWorld, const Character& aCharacter, SaveKey aKey);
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
    Reject,
    Admit
};
[[nodiscard]] EntryStep DecideEntry(WorldId aWorld, const EntryStatus& aCurrent, const EntryStatus& aNotice);
[[nodiscard]] ReplyStep DecideReply(const EntryStatus& aStatus, bool aAwaitingWorld, size_t aSent, size_t aSize,
                                    const EntryStatus& aReply);
} // namespace Coop
