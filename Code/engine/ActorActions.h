#pragma once

struct TESActionData;

// Our calls into the action performer beside its hook (Animation.cpp, 38949).
namespace ActorActions
{
// PerformComplexAction (38953) as a replayed action: our hook takes it without recording it.
bool Force(TESActionData* apAction) noexcept;
// PerformComplexAction (38953) for a host-granted local pair: StartPairHook lets it through, PerformAction records and sends it.
bool PerformGrantedPair(TESActionData* apAction) noexcept;
} // namespace ActorActions
