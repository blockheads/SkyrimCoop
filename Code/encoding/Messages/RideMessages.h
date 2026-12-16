#pragma once
#include <Values/Riding.h>
#include <Wire/Message.h>

namespace Payloads
{
using Coop::Boarding;
using Coop::BoardingResult;
using Coop::Horse;
using Coop::HorseReport;
using Coop::RideEnd;
using Coop::RidePress;
using Coop::RideRefusal;
// clang-format off
} // namespace Payloads
struct RequestHorseReport final : MessageOf<Payloads::HorseReport, kRequestHorseReport> {};
struct RequestRide final : MessageOf<Payloads::RidePress, kRequestRide> {};
struct RequestBoardingResult final : MessageOf<Payloads::BoardingResult, kRequestBoardingResult> {};
struct RequestRideEnd final : MessageOf<Payloads::RideEnd, kRequestRideEnd> {};
struct NotifyHorse final : MessageOf<Payloads::Horse, kNotifyHorse> {};
struct NotifySeatOffer final : MessageOf<Payloads::Boarding, kNotifySeatOffer> {};
struct NotifyRideRefused final : MessageOf<Payloads::RideRefusal, kNotifyRideRefused> {};
// clang-format on
