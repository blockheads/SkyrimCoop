#pragma once

#include <Wire/Message.h>
#include <Messages/ActorStateMessages.h>
#include <Messages/AnimationMessages.h>
#include <Messages/CharacterMessages.h>
#include <Messages/CombatMessages.h>
#include <Messages/CrimeMessages.h>
#include <Messages/DeathMessages.h>
#include <Messages/DialogueMessages.h>
#include <Messages/ItemMessages.h>
#include <Messages/JoinMessages.h>
#include <Messages/MagicMessages.h>
#include <Messages/MountMessages.h>
#include <Messages/MovementMessages.h>
#include <Messages/PhysicsMessages.h>
#include <Messages/ScriptMessages.h>
#include <Messages/SessionMessages.h>
#include <Messages/TimeMessages.h>
#include <Messages/ToolMessages.h>
#include <Messages/TravelMessages.h>
#include <Messages/WorldMessages.h>
#include <Wire/MetaMessage.h>

struct RequestMessageFactory
{
    std::unique_ptr<RequestMessage> Extract(Wire::Buffer::Reader& aReader) const noexcept;

    // acFunc with each request's MetaMessage, in opcode order (Opcodes.h), until it returns true.
    template <class T> static void Visit(const T& acFunc)
    {
#define COOP_VISIT(aName)                                                                                              \
    if (const ::details::MetaMessage<aName> cMeta; acFunc(cMeta))                                                    \
        return;
        COOP_REQUESTS(COOP_VISIT)
#undef COOP_VISIT
    }
};
