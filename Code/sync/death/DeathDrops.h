#pragma once

namespace DeathDrops
{
// Actor::DropHeldItemsOnDeath (37320) skipped for a player's character in a session: what it held stays in its hands,
// out of reach, and its respawn equips it again (docs/re/systems/death-drops.md).
[[nodiscard]] constexpr bool Kept(bool aPlayer, bool aOnline) noexcept
{
    return aPlayer && aOnline;
}

// What a kept body's hands hold neither weighs into a grab of its corpse (NiAVObject::GetTotalMass 26020, by which
// CreateMouseSprings 40555 weakens the spring) nor collides: it drags as a stripped corpse, not anchored by its weapon
// on the floor (physics.md, "Dragging a corpse").
[[nodiscard]] constexpr bool HeldIsBody(bool aKept, bool aDead) noexcept
{
    return !(aKept && aDead);
}
} // namespace DeathDrops
