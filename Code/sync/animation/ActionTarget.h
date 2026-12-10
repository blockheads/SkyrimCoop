#pragma once

struct ActionEvent;

// An action's target between games: an actor by its session id (ActionEvent::TargetActor), any other reference by
// its form id (the same in both games; a temporary one names nothing there and is dropped). Game thread.
namespace ActionTarget
{
void ToNetwork(ActionEvent& aAction) noexcept;
void FromNetwork(ActionEvent& aAction) noexcept;
} // namespace ActionTarget
