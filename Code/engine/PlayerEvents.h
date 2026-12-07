#pragma once

// The player's race switches (TESSwitchRaceCompleteEvent), level writes (TESActorBaseData::SetLevel 14385) and its
// base's spell list changes (the change funnel, 0x10) raised as PlayerFormChangeEvent.
// On while anyone started them (HostEngine, GuestEngine).
namespace PlayerEvents
{
void Start() noexcept;
void Stop() noexcept;
} // namespace PlayerEvents
