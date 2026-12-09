#pragma once

#include <Misc/BGSStoryEvent.h>
#include <Messages/ScriptMessages.h>

#include <cstdint>
#include <optional>

struct Actor;
struct OwnStoryEvent;

// A player's story events, and whom the story manager judges each for (party-model.md rule 4,
// docs/re/systems/story-manager.md).
namespace StoryEvents
{
// CLOC's registered index (QuestEvents.h): what AddEvent_Impl (32359) is given for a location change.
[[nodiscard]] uint32_t LocationChangeIndex() noexcept;

// On while a guest: each story event this game raises is an OwnStoryEvent, for the host's story manager (the
// engine's quest starts aside).
void SetSends(bool aSends) noexcept;
// Its members as the session names them; none for one naming another game's actor (that game raises its own: a kill,
// an assault) or a type not here.
[[nodiscard]] std::optional<StoryEvent> ToSend(const OwnStoryEvent& acEvent) noexcept;
// Queued as the engine queues its player's, judged for aCharacter (a guest's on the host): its id, 0 when this game
// has no such type or its members do not fit it.
uint32_t Raise(const StoryEvent& acEvent, const Actor& aCharacter) noexcept;

// What the story manager does with an event it processes (BGSStoryManager.cpp): skipped (an arrival the party already
// had, or its character gone), or judged for pJudged in place of this game's player (none: the player).
struct Verdict
{
    bool Process = true;
    Actor* pJudged = nullptr;
};
[[nodiscard]] Verdict Judge(const BGSStoryEvent& acEvent) noexcept;
// The event left the queue (processed, not timed out).
void Done(uint32_t aId) noexcept;
} // namespace StoryEvents
