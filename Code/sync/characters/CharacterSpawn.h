#pragma once

#include <Structs/CharacterMessages.h>

#include <limits>

// What others spawn for a character its owner announced (aPlayerId: the owner's, for players).
[[nodiscard]] inline NotifyCharacterSpawn SpawnFromAnnouncement(const AnnounceCharacterRequest& acAnnouncement, uint32_t aSessionId,
                                                                uint32_t aPlayerId) noexcept
{
    const bool cIsPlayer = acAnnouncement.ReferenceId == GameId{0, 0x14};
    const bool cIsTemporary = acAnnouncement.ReferenceId.ModId == std::numeric_limits<uint32_t>::max();

    NotifyCharacterSpawn spawn;
    spawn.SessionId = aSessionId;
    spawn.Tick = acAnnouncement.Tick;
    // A game reference everyone has is found by its id; the player and temporary references are
    // created from their base and appearance instead.
    if (!cIsPlayer && !cIsTemporary)
        spawn.FormId = acAnnouncement.ReferenceId;
    spawn.BaseId = acAnnouncement.FormId;
    spawn.CellId = acAnnouncement.CellId;
    spawn.Position = acAnnouncement.Position;
    spawn.Rotation = acAnnouncement.Rotation;
    spawn.ChangeFlags = acAnnouncement.ChangeFlags;
    spawn.AppearanceBuffer = acAnnouncement.AppearanceBuffer;
    spawn.LatestAction = acAnnouncement.LatestAction;
    spawn.GraphState = acAnnouncement.GraphState;
    spawn.Record = acAnnouncement.Record;
    spawn.PerksContent = acAnnouncement.PerksContent;
    spawn.EffectIds = acAnnouncement.EffectIds;
    spawn.HeldEffects = acAnnouncement.HeldEffects;
    spawn.FaceTints = acAnnouncement.FaceTints;
    spawn.Weight = acAnnouncement.Weight;
    spawn.InitialActorValues = acAnnouncement.CurrentActorData.InitialActorValues;
    spawn.PlayerId = cIsPlayer ? aPlayerId : 0;
    spawn.IsDead = acAnnouncement.CurrentActorData.IsDead;
    spawn.IsPlayer = cIsPlayer;
    spawn.CommanderId = acAnnouncement.CommanderId;
    return spawn;
}
