#pragma once

// The manager that keeps references a quest or script holds persistent (BGSDynamicPersistenceManager: PromoteList
// 15328, PromoteReference 15330, DemoteReference 15331; form-state.md).
struct BGSDynamicPersistenceManager
{
    // Null before the game made it (400326).
    static BGSDynamicPersistenceManager* Get() noexcept;
};
