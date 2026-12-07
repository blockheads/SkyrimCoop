#pragma once

#include <Wire/Message.h>
#include <algorithm>
#include <Structs/CharacterMessages.h>
#include <Structs/CharacterSummary.h>
#include <Structs/GameId.h>
#include <Structs/GameVersions.h>
#include <Structs/Mods.h>
#include <Structs/PlayerRecord.h>
#include <Structs/TimeModel.h>
#include <Wire/Buffer.h>
#include <vector>

namespace Payloads
{
struct AuthenticationRequest
{
    GameVersions Game{};
    std::string Version{};
    Mods UserMods{};
    std::string Username{};
    GameId WorldSpaceId{};
    GameId CellId{};
    uint16_t Level{};
    TimeModel PlayerTime{};
    // The player's account (PlayerRecord::Account), and the character it joins as (PlayerRecord::CharacterId; none
    // while it picks).
    std::string PlayerKey{};
    uint64_t CharacterId{};
    // The host's gate, then its save (JoinService): no player yet.
    bool WantsWorld{};
    // Its game brings a character of its own (joined from a game it plays), for a host's save that has none.
    bool HasCharacter{};
    // The player picks its character first: the host answers with the characters its save keeps for PlayerKey's account.
    bool Choosing{};
    // The saves its store holds (their SHA-256 ids): the host encodes the next one against the newest it still has.
    std::vector<std::string> HeldSaves;
    static constexpr uint64_t kMaxHeldSaves = 16;

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        // The tail last: another build's request still reads up to Version, and is refused with it.
        aArchive(Game, Version, UserMods, Username, WorldSpaceId, CellId, Level, PlayerTime, PlayerKey, WantsWorld, HasCharacter,
                 Wire::List(HeldSaves, kMaxHeldSaves), Wire::Tail(Choosing), Wire::Tail(CharacterId));
        // A save's id is a SHA-256: anything else and none are kept.
        if constexpr (TArchive::kReading)
            if (std::ranges::any_of(HeldSaves, [](const std::string& acSave) { return acSave.size() != 32; }))
                HeldSaves.clear();
    }
    bool operator==(const AuthenticationRequest&) const noexcept = default;
};
} // namespace Payloads
struct AuthenticationRequest final : MessageOf<Payloads::AuthenticationRequest, kAuthenticationRequest> {};

namespace Payloads
{
struct AuthenticationResponse
{
    enum class ResponseType : uint8_t
    {
        kAccepted,
        kWrongVersion,
        kModsMismatch,
        // Keep active refusal codes stable after the unused upstream reasons.
        kSessionFull = 5,
        kWrongGame,
        // A main menu join passed the gate: the host's save follows (NotifySaveChunk).
        kWorldFollows,
        // The host's game could not save for it.
        kTransferFailed,
        // Neither the host's save nor the joining game has a character for it.
        kNoCharacter,
    };


    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Type, Version, Game, UserMods, Difficulty, PlayerId, CharacterId, World);
    }
    bool operator==(const AuthenticationResponse&) const noexcept = default;

    ResponseType Type;
    // The host's build and game: what a refused game differs from.
    std::string Version;
    GameVersions Game{};
    Mods UserMods{};
    uint32_t Difficulty{};
    uint32_t PlayerId{};
    // The session id of the player's character, which its game announces under it.
    uint32_t CharacterId{};
    // The host's world (JoinService::WorldId): a guest's character records the one it last played in.
    std::string World;
};
} // namespace Payloads
struct AuthenticationResponse final : MessageOf<Payloads::AuthenticationResponse, kAuthenticationResponse> {};

// Joining from the main menu and the characters the host's save keeps (docs/design/join-flow.md, "As built").

namespace Payloads
{
// A guest's character, for the host's save: on joining and on its changes.
struct PlayerRecordRequest
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Record); }
    bool operator==(const PlayerRecordRequest&) const noexcept = default;

    PlayerRecord Record{};
};
} // namespace Payloads
struct PlayerRecordRequest final : MessageOf<Payloads::PlayerRecordRequest, kPlayerRecordRequest> {};

namespace Payloads
{
// A guest to the host: the saves its store holds now (their ids), after one came in or was dropped.
struct SaveHeld
{
    static constexpr size_t kMaxSaves = 16;


    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Saves, kMaxSaves)); }
    bool operator==(const SaveHeld&) const noexcept = default;

    std::vector<std::string> Saves; // SHA-256 ids, 32 binary bytes each
};
} // namespace Payloads
struct SaveHeldRequest final : MessageOf<Payloads::SaveHeld, kSaveHeldRequest> {};

namespace Payloads
{
// A piece of a save on its way (docs/design/join-flow.md, "Save sync"): the save's image encoded against Base.
struct SaveChunk
{
    static constexpr uint32_t kMaxData = 32 * 1024;


    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Save, Base, Size, Total, Offset, Ahead, Data);
    }
    bool operator==(const SaveChunk&) const noexcept = default;

    std::string Save;  // the image's SHA-256 id, 32 binary bytes
    std::string Base;  // the id of the image it is encoded against; empty: against none
    uint32_t Size{};   // the image's size
    uint32_t Total{};  // the encoded save's size
    uint32_t Offset{}; // this piece's offset in the encoded save
    bool Ahead{};      // sent while playing, for a later load; false: this game loads it now
    std::string Data;  // at most kMaxData bytes
};
} // namespace Payloads
struct NotifySaveChunk final : MessageOf<Payloads::SaveChunk, kNotifySaveChunk> {};

namespace Payloads
{
// The host to a join that asked (AuthenticationRequest::Choosing): the characters its save keeps for that player, then
// the connection closes (JoinService's picker). Its own message: the authentication's bytes stay readable across builds.
struct CharacterChoices
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Characters, CharacterSummary::kMaxCharacters)); }
    bool operator==(const CharacterChoices&) const noexcept = default;

    std::vector<CharacterSummary> Characters;
};
} // namespace Payloads
struct NotifyCharacterChoices final : MessageOf<Payloads::CharacterChoices, kNotifyCharacterChoices> {};

namespace Payloads
{
// The host's game cannot save yet (a menu that allows no save, such as a conversation, is open): the join waits for it.
struct SaveWaiting
{
    template <class TArchive> void Fields(TArchive&) noexcept
    {
    }
    bool operator==(const SaveWaiting&) const noexcept = default;
};
} // namespace Payloads
struct NotifySaveWaiting final : MessageOf<Payloads::SaveWaiting, kNotifySaveWaiting> {};
