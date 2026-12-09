#pragma once

#include <Primitives.h>
#include <Misc/BSString.h>

#include <cstddef>
#include <cstdint>

// A queued story event (CommonLibSSE-NG BGSStoryEvent), built from its raw event by 32330: each member a reference
// handle or a number in its low 32 bits, or a form.
struct BGSStoryEvent
{
    uint32_t id;         // 00, AddEvent_Impl's (32359)
    uint32_t index;      // 04, its type's registered index
    uint64_t members[6]; // 08
};
static_assert(sizeof(BGSStoryEvent) == 0x38);

// A registered event type's member (CommonLibSSE-NG BGSStoryEventMember).
struct BGSStoryEventMember
{
    uint32_t type;     // 00, StoryEventRules::MemberType
    uint32_t uniqueID; // 04
    BSString name;     // 08
};
static_assert(sizeof(BGSStoryEventMember) == 0x18);

// An event type the engine registers (CommonLibSSE-NG BGSRegisteredStoryEvent, a story node's ENAM).
struct BGSRegisteredStoryEvent
{
    uint32_t uniqueID;                       // 00, four characters: 'CLOC'
    uint32_t pad04;
    GameArray<BGSStoryEventMember>* members; // 08
    BSString name;                           // 10
    bool immediate;                          // 20
};
static_assert(sizeof(BGSRegisteredStoryEvent) == 0x28);

// CommonLibSSE-NG BGSStoryEventManager (22790): its event types, by their registered index.
struct BGSStoryEventManager
{
    static BGSStoryEventManager* Get() noexcept;

    GameArray<BGSRegisteredStoryEvent> registeredEvents; // 00
};
static_assert(offsetof(BGSStoryEventManager, registeredEvents) == 0);
