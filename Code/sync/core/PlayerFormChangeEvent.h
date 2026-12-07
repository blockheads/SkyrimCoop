#pragma once

/**
 * @brief This game's player changed race or level, or its base's spell list (PlayerEvents).
 */
struct PlayerFormChangeEvent
{
    // The base's TESSpellList changed (its shouts: Actor::AddShout/RemoveShout 38718/38719 record 0x10).
    bool SpellList{false};
};
