#pragma once

#include <Structs/Tints.h>
#include <characters/FaceGenComponent.h>
#include <core/World.h>

// Shared by CharacterService's files (CharacterService*.cpp).
// A player's copy's face tints, kept for its head (painted by the engine once it is built).
inline void KeepFaceTints(World& aWorld, entt::entity aEntity, const Tints& acTints) noexcept
{
    if (!acTints.Entries.empty())
        aWorld.emplace_or_replace<FaceGenComponent>(aEntity).FaceTints = acTints;
}

// TESNPC change flags the player's copies are made from: race, sex and face (NPC_ChangeForm 0x2000000, 0x1000000, 0x800).
constexpr uint32_t kPlayerLooksFlags = 0x3000800;
