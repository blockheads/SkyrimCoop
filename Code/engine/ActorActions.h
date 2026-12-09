#pragma once

struct TESActionData;

// Our calls into the action performer beside its hook (Animation.cpp, 38949).
namespace ActorActions
{
// Skyrim's own action, past our hook: not captured or sent (a replay's get-up).
bool Perform(TESActionData* apAction) noexcept;
// PerformComplexAction (38953) as a replayed action: our hook takes it without recording it.
bool Force(TESActionData* apAction) noexcept;
} // namespace ActorActions
