#pragma once
#include <Wire/Message.h>
#include <Values/StoryEvent.h>

namespace Payloads
{
using StoryEventRequest = Coop::StoryDeed;
} // namespace Payloads
struct StoryEventRequest final : MessageOf<Payloads::StoryEventRequest, kStoryEventRequest> {};
