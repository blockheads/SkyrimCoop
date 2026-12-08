#pragma once

#include <deque>
#include <list>
#include <map>
#include <memory>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <Wire/Message.h>
#include <Structs/ActorStateMessages.h>
#include <Structs/AnimationMessages.h>
#include <Structs/CharacterMessages.h>
#include <Structs/CombatMessages.h>
#include <Structs/CrimeMessages.h>
#include <Structs/DeathMessages.h>
#include <Structs/DialogueMessages.h>
#include <Structs/FollowerMessages.h>
#include <Structs/ItemMessages.h>
#include <Structs/JoinMessages.h>
#include <Structs/MagicMessages.h>
#include <Structs/MountMessages.h>
#include <Structs/MovementMessages.h>
#include <Structs/PhysicsMessages.h>
#include <Structs/ScriptMessages.h>
#include <Structs/SessionMessages.h>
#include <Structs/TimeMessages.h>
#include <Structs/ToolMessages.h>
#include <Structs/TravelMessages.h>
#include <Structs/WorldMessages.h>
#include <Wire/MetaMessage.h>

struct NotifyMessageFactory
{
    std::unique_ptr<NotifyMessage> Extract(Wire::Buffer::Reader& aReader) const noexcept;

    // acFunc with each notification's MetaMessage, in opcode order (Opcodes.h), until it returns true.
    template <class T> static void Visit(const T& acFunc)
    {
#define COOP_VISIT(aName)                                                                                              \
    if (const ::details::MetaMessage<aName> cMeta; acFunc(cMeta))                                                    \
        return;
        COOP_NOTIFICATIONS(COOP_VISIT)
#undef COOP_VISIT
    }
};
