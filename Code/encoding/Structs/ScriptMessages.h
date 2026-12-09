#pragma once

#include <Wire/Message.h>
#include <Structs/WorldMessages.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <span>
#include <vector>

namespace Payloads
{
// A script's call one game sends to others, as PartyRules::RouteOf decided.
struct RoutedCall
{
    bool operator==(const RoutedCall&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::Bits<2>(To), SessionId, Source, ReplyId, Call, Wire::Bits<2>(Controls));
        if constexpr (TArchive::kReading)
        {
            To = std::min(To, CallTo::kPicker);
            Controls = Controls > CallControls::kGivesBack ? CallControls::kNone : Controls;
        }
    }

    CallTo To{};
    uint32_t SessionId{}; // kHost: the sender's character (the host fills it in); kOwner, kPicker: the player's character
    uint32_t Source{};    // kOthers: the sending game's player id (the host fills it in), whose cutscene it is
    uint32_t ReplyId{};   // kOwner, a native returning a value: the host's script waits for PlayerNativeResult; kOthers,
                          // a latent call: its key, the sender's stack (CallEnded); 0: none
    ScriptCall Call{};    // its self: an image-space modifier, a music type, an actor; None for a global native
    CallControls Controls{}; // kOthers: a cutscene taking or giving back the controls (the host keeps it for a joiner)
};

// A latent party call returned on the game that made it (a story's Message.Show answered): its copies on the other
// games end with the same result (docs/design/party-calls.md, "A box's answer").
struct CallEnded
{
    bool operator==(const CallEnded&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Source, Key, Result); }

    uint32_t Source{}; // the sending game's player id (the host fills it in)
    uint32_t Key{};    // RoutedCall::ReplyId
    ScriptValue Result;
};

// What a native on the player returned on the guest's game, for the host's script waiting on it (PlayerNative::ReplyId);
// or what the host's game returned for a guest's script waiting on it (a created reference, one-simulator.md piece 7).
struct PlayerNativeResult
{
    bool operator==(const PlayerNativeResult&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ReplyId, Result, SessionId); }

    uint32_t ReplyId{};
    ScriptValue Result; // None also when it did not run there (the guest left, an argument not there)
    uint32_t SessionId{}; // from the host's game: the asking guest's character; 0: for the host's game
};

// The quests that are one per player (docs/design/system-quests.md), learned by a game whose player's own script
// called into one: a guest's to the host, the host's whole list to every game.
struct SystemQuests
{
    bool operator==(const SystemQuests&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Quests, 0xFFFF)); }

    std::vector<GameId> Quests;
};
} // namespace Payloads

struct RoutedCallRequest final : MessageOf<Payloads::RoutedCall, kRoutedCallRequest> {};
struct NotifyRoutedCall final : MessageOf<Payloads::RoutedCall, kNotifyRoutedCall> {};
struct CallEndedRequest final : MessageOf<Payloads::CallEnded, kCallEndedRequest> {};
struct NotifyCallEnded final : MessageOf<Payloads::CallEnded, kNotifyCallEnded> {};
struct PlayerNativeResultRequest final : MessageOf<Payloads::PlayerNativeResult, kPlayerNativeResultRequest> {};
struct NotifyPlayerNativeResult final : MessageOf<Payloads::PlayerNativeResult, kNotifyPlayerNativeResult> {};
struct SystemQuestsRequest final : MessageOf<Payloads::SystemQuests, kSystemQuestsRequest> {};
struct NotifySystemQuests final : MessageOf<Payloads::SystemQuests, kNotifySystemQuests> {};

// A player's story event the host's story manager judges for that player's character (party-model.md rule 4): any
// type the engine registers (CLOC, CRFT, SKIL, a mod's SCPT...), its members as the type lays them out
// (docs/re/systems/story-manager.md, "A guest's story events").
struct StoryEvent
{
    struct Member
    {
        enum Kind : uint8_t
        {
            kNone,      // a null member, or one the session cannot name (a created reference)
            kCharacter, // the player whose event it is: its character on the host
            kReference, // a world reference (a workbench, a container)
            kForm,      // a form, location or keyword
            kInteger,
        };

        bool operator==(const Member&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept
        {
            aArchive(Wire::Bits<8>(Type));
            if (Type == kReference || Type == kForm)
                aArchive(Form);
            else if (Type == kInteger)
                aArchive(Value);
        }

        Kind Type = kNone;
        GameId Form;      // kReference, kForm
        uint32_t Value = 0; // kInteger
    };
    // A type has at most this many members (BGSStoryEvent's).
    static constexpr size_t kMaxMembers = 6;
    // A type's id from its four characters, as the engine holds them: TypeOf("CLOC").
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays): a four-character literal, its length checked
    static constexpr uint32_t TypeOf(const char (&acId)[5]) noexcept
    {
        uint32_t type = 0;
        for (const char cChar : std::views::reverse(std::span(acId).first<4>()))
            type = type << 8 | static_cast<uint8_t>(cChar);
        return type;
    }

    bool operator==(const StoryEvent&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::Bits<32>(Type), Wire::List(Members, kMaxMembers)); }

    uint32_t Type = 0;      // its registered type's id, four characters (BGSRegisteredStoryEvent::uniqueID): 'CLOC'
    uint32_t Character = 0; // the session id of the character it is judged for (the host's rule fills it)
    std::vector<Member> Members;
};

namespace Payloads
{
// A guest's story event its own game cannot judge (its story manager starts no quest): raised in the host's game.
struct StoryEventRequest
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Event); }
    bool operator==(const StoryEventRequest&) const noexcept = default;

    StoryEvent Event;
};
} // namespace Payloads
struct StoryEventRequest final : MessageOf<Payloads::StoryEventRequest, kStoryEventRequest> {};
