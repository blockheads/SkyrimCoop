#pragma once
#include <Values/Followers.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::FollowerPress;
using Coop::PartyFollower;
// clang-format off
} // namespace Payloads
struct RequestFollowerPress final : MessageOf<Payloads::FollowerPress, kRequestFollowerPress> {};
struct NotifyFollower final : MessageOf<Payloads::PartyFollower, kNotifyFollower> {};
// clang-format on
