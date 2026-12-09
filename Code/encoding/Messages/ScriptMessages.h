#pragma once

#include <Wire/Message.h>
#include <Messages/WorldMessages.h>
#include <Values/ActorWhereabouts.h>
#include <Values/BodyFrame.h>
#include <Values/GameId.h>
#include <Values/GraphOps.h>
#include <Values/Inventory.h>
#include <Values/Perks.h>
#include <Values/Recipe.h>
#include <Values/RecordPart.h>
#include <Values/ScriptValue.h>
#include <Values/StoryEvent.h>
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
            To = std::min(To, CallTo::kOthers);
            Controls = Controls > CallControls::kGivesBack ? CallControls::kNone : Controls;
        }
    }

    CallTo To{};
    uint32_t SessionId{}; // kHost: the sender's character (the host fills it in); kOwner: the guest's character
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
