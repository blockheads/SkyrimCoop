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
#include <Messages/ActorStateMessages.h>
#include <Messages/AnimationMessages.h>
#include <Messages/BodyMessages.h>
#include <Messages/FollowerMessages.h>
#include <Messages/CharacterMessages.h>
#include <Messages/CharacterSheetMessages.h>
#include <Messages/CombatMessages.h>
#include <Messages/FightMessages.h>
#include <Messages/ObjectMessages.h>
#include <Messages/PairMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <Messages/RideMessages.h>
#include <Messages/ArrivalMessages.h>
#include <Messages/PlaybackMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/CrimeMessages.h>
#include <Messages/DeathMessages.h>
#include <Messages/ConversationMessages.h>
#include <Messages/DialogueMessages.h>
#include <Messages/HolderMessages.h>
#include <Messages/JusticeMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/ItemMessages.h>
#include <Messages/JoinMessages.h>
#include <Messages/MagicMessages.h>
#include <Messages/MapMessages.h>
#include <Messages/MountMessages.h>
#include <Messages/MovementMessages.h>
#include <Messages/PhysicsMessages.h>
#include <Messages/ScriptMessages.h>
#include <Messages/SceneMessages.h>
#include <Messages/StoryCallMessages.h>
#include <Messages/SessionMessages.h>
#include <Messages/SorceryMessages.h>
#include <Messages/StealthMessages.h>
#include <Messages/TimeMessages.h>
#include <Messages/ToolMessages.h>
#include <Messages/TravelMessages.h>
#include <Messages/WorldMessages.h>
#include <type_traits>

struct NotifyMessageFactory
{
    std::unique_ptr<NotifyMessage> Extract(Wire::Buffer::Reader& aReader) const noexcept;

    // acFunc with each notification's std::type_identity, in opcode order (Opcodes.h), until it returns true.
    template <class T> static void Visit(const T& acFunc)
    {
#define COOP_VISIT(aName)                                                                                              \
    if (const std::type_identity<aName> cMeta; acFunc(cMeta))                                                          \
        return;
        COOP_NOTIFICATIONS(COOP_VISIT)
#undef COOP_VISIT
    }
};
