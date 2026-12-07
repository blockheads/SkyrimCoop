#pragma once

#include <Structs/ActionEvent.h>
#include <Structs/Movement.h>
#include <Wire/Archive.h>

#include <vector>

// An actor's movement since its last send, and the actions it took.
struct ReferenceUpdate
{
    // Generous: the actions one actor queues between two sends, and the actors one game moves.
    static constexpr uint64_t kMaxActionEvents = 1024;
    static constexpr uint64_t kMaxPerMessage = 4096;

    Movement UpdatedMovement{};
    std::vector<ActionEvent> ActionEvents{};

    bool operator==(const ReferenceUpdate&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(UpdatedMovement, Wire::List(ActionEvents, kMaxActionEvents)); }
};
