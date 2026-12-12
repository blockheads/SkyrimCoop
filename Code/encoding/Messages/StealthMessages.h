#pragma once
#include <Values/Detection.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::Exposure;
using StealthEye = Coop::EyeReading;
} // namespace Payloads

struct RequestExposure final : MessageOf<Payloads::Exposure, kRequestExposure> {};
struct NotifyStealthEye final : MessageOf<Payloads::StealthEye, kNotifyStealthEye> {};
