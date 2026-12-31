#pragma once

#include <Wire/Message.h>
#include <Messages/BodyMessages.h>
#include <Messages/FollowerMessages.h>
#include <Messages/CharacterSheetMessages.h>
#include <Messages/FightMessages.h>
#include <Messages/ObjectMessages.h>
#include <Messages/PairMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <Messages/RideMessages.h>
#include <Messages/ArrivalMessages.h>
#include <Messages/PlaybackMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/DeathMessages.h>
#include <Messages/ConversationMessages.h>
#include <Messages/HolderMessages.h>
#include <Messages/JusticeMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/JoinMessages.h>
#include <Messages/MapMessages.h>
#include <Messages/ScriptMessages.h>
#include <Messages/SceneMessages.h>
#include <Messages/StoryCallMessages.h>
#include <Messages/SorceryMessages.h>
#include <Messages/StealthMessages.h>
#include <Messages/TimeMessages.h>
#include <Messages/ToolMessages.h>
#include <Messages/TravelMessages.h>
#include <Messages/WorldMessages.h>
#include <type_traits>

struct RequestMessageFactory
{
    std::unique_ptr<RequestMessage> Extract(Wire::Buffer::Reader& aReader) const noexcept;

    // acFunc with each request's std::type_identity, in opcode order (Opcodes.h), until it returns true.
    template <class T> static void Visit(const T& acFunc)
    {
#define COOP_VISIT(aName)                                                                                              \
    if (const std::type_identity<aName> cMeta; acFunc(cMeta))                                                          \
        return;
        COOP_REQUESTS(COOP_VISIT)
#undef COOP_VISIT
    }
};

// Calls the handler that takes this request's own type. A request without one does not build.
template <class T> void Dispatch(const RequestMessage& acRequest, const T& acHandlers)
{
#define COOP_DISPATCH(aName)                                                                                           \
    if (const auto* request = MessageAs<aName>(acRequest))                                                             \
        return acHandlers(*request);
    COOP_REQUESTS(COOP_DISPATCH)
#undef COOP_DISPATCH
}
