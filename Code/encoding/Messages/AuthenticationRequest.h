#pragma once

#include "Message.h"
#include <vector>
#include <Structs/Mods.h>
#include <Wire/Buffer.h>
#include <Structs/GameId.h>
#include <Structs/GameVersions.h>
#include <Structs/TimeModel.h>

struct AuthenticationRequest final : RequestMessage
{
    static constexpr RequestOpcode Opcode = kAuthenticationRequest;

    AuthenticationRequest()
        : RequestMessage(Opcode)
    {
    }

    virtual ~AuthenticationRequest() = default;

    void SerializeRaw(Wire::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(Wire::Buffer::Reader& aReader) noexcept override;

    bool operator==(const AuthenticationRequest& achRhs) const noexcept
    {
        return GetOpcode() == achRhs.GetOpcode() && Game == achRhs.Game && Version == achRhs.Version && UserMods == achRhs.UserMods && Username == achRhs.Username &&
               WorldSpaceId == achRhs.WorldSpaceId && CellId == achRhs.CellId && Level == achRhs.Level
            && PlayerTime == achRhs.PlayerTime && PlayerKey == achRhs.PlayerKey && CharacterId == achRhs.CharacterId && WantsWorld == achRhs.WantsWorld &&
               HasCharacter == achRhs.HasCharacter && Choosing == achRhs.Choosing && HeldSaves == achRhs.HeldSaves;
    }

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
};
