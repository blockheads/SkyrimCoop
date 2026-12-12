#pragma once
#include <Values/BodyMotion.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::BodyEdit;
using Coop::BodyId;
using Coop::BodySample;
using Coop::BodySetting;
using Coop::BodyTrack;
// clang-format off
} // namespace Payloads
struct RequestBodyEdit final : MessageOf<Payloads::BodyEdit, kRequestBodyEdit> {};
struct RequestBodySample final : MessageOf<Payloads::BodySample, kRequestBodySample> {};
struct RequestBodyRest final : MessageOf<Payloads::BodyId, kRequestBodyRest> {};
struct NotifyBodyTrack final : MessageOf<Payloads::BodyTrack, kNotifyBodyTrack> {};
struct NotifyBodySample final : MessageOf<Payloads::BodySample, kNotifyBodySample> {};
struct NotifyBodySetting final : MessageOf<Payloads::BodySetting, kNotifyBodySetting> {};
struct NotifyBodyRefused final : MessageOf<Payloads::BodyId, kNotifyBodyRefused> {};
// clang-format on
