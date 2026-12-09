// SkyrimBridge: this game's player (IPlayerBridge).
#include "SkyrimBridgeInternal.h"
#include <movement/CheckedPlacement.h>
#include <Havok/Raycast.h>
#include <Functions/References.h>
#include <WorldCalls.h>
#include <ItemCalls.h>
#include <TravelCalls.h>
#include <DeathCalls.h>

uint32_t SkyrimBridge::GetPlayerFormId() const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    return pPlayer ? pPlayer->formID : 0;
}

uint32_t SkyrimBridge::GetPlayerBaseNpcFormId() const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (pPlayer && pPlayer->baseForm)
        return pPlayer->baseForm->formID;
    return 0;
}

void SkyrimBridge::GetPlayerPosition(float& aX, float& aY, float& aZ) const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (pPlayer)
    {
        aX = pPlayer->position.x;
        aY = pPlayer->position.y;
        aZ = pPlayer->position.z;
    }
}

uint32_t SkyrimBridge::GetPlayerParentCellId() const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (pPlayer && pPlayer->parentCell)
        return pPlayer->parentCell->formID;
    return 0;
}

uint32_t SkyrimBridge::GetPlayerWorldSpaceId() const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (pPlayer)
    {
        if (const TESWorldSpace* pWS = pPlayer->GetWorldSpace())
            return pWS->formID;
    }
    return 0;
}

void SkyrimBridge::SetPlayerWaypoint(float aX, float aY, float aZ, uint32_t aWorldSpaceFormId) noexcept
{
    BridgeTrail::Record("SetPlayerWaypoint", aWorldSpaceFormId);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESForm* pWorldOrCell = TESForm::GetById(aWorldSpaceFormId);
    // 40535 reads the form's type without a null check.
    if (!pPlayer || !pWorldOrCell || (pWorldOrCell->formType != FormType::WorldSpace && pWorldOrCell->formType != FormType::Cell))
        return;
    NiPoint3 pos;
    pos.x = aX;
    pos.y = aY;
    pos.z = aZ;
    TravelCalls::SetWaypoint(*pPlayer, &pos, pWorldOrCell);
}

void SkyrimBridge::RemovePlayerWaypoint() noexcept
{
    BridgeTrail::Record("RemovePlayerWaypoint", 0);
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        TravelCalls::RemoveWaypoint(*pPlayer);
}

bool SkyrimBridge::IsPlayerAlive() const noexcept
{
    if (const PlayerCharacter* pPlayer = PlayerCharacter::Get())
        return !pPlayer->IsDead();
    return false;
}

bool SkyrimBridge::IsPlayerMounted() const noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    return pPlayer && pPlayer->extraData.Contains(ExtraDataType::Interaction);
}

bool SkyrimBridge::IsPlayerGettingOnOffMount() const noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    return pPlayer && ((pPlayer->flags2 & Actor::GETTING_ON_OFF_MOUNT) || pPlayer->InPairClip());
}

bool SkyrimBridge::PlayerEndsMountPair() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || (pPlayer->flags2 & Actor::GETTING_ON_OFF_MOUNT) || !pPlayer->InPairClip())
        return false;
    pPlayer->EndMountPair();
    return true;
}

void SkyrimBridge::PlayerStopRiding() noexcept
{
    if (auto* pPlayer = PlayerCharacter::Get())
        pPlayer->StopRidingQuick();
}

bool SkyrimBridge::PlayerSitOnMountQuick(const CopyActor& acMount) noexcept
{
    BridgeTrail::Record("PlayerSitOnMountQuick", acMount.FormId());
    auto* pPlayer = PlayerCharacter::Get();
    Actor* pMount = GetActor(acMount.FormId());
    return pPlayer && pMount && pPlayer->SitOnMountQuick(pMount);
}

void SkyrimBridge::PlayerTakeReins(const OwnedActor& acMount) noexcept
{
    BridgeTrail::Record("PlayerTakeReins", acMount.FormId());
    auto* pPlayer = PlayerCharacter::Get();
    Actor* pMount = GetActor(acMount.FormId());
    if (!pPlayer || !pMount)
        return;
    pMount->EndMountPair();
    pMount->HoldRider(pPlayer, true);
    pPlayer->StartedRiding(pMount);
    pMount->EvaluatePackageNow();
}

void SkyrimBridge::HoldPlayerDeathReload(bool aHold) noexcept
{
    BridgeTrail::Record("HoldPlayerDeathReload", static_cast<uint32_t>(aHold));
    DeathCalls::HoldDeathReload(aHold);
    // Older builds saved the player essential (going down instead of dying in a session).
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get(); aHold && pPlayer)
        pPlayer->SetEssentialEx(false);
}

void SkyrimBridge::RevivePlayer() noexcept
{
    BridgeTrail::Record("RevivePlayer", 0);
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        DeathCalls::Revive(*pPlayer);
}

void SkyrimBridge::EndPlayerRagdoll() noexcept
{
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        QueueRagdollOutOfWorld(*pPlayer);
}

bool SkyrimBridge::PlacePlayerBeside(const glm::vec3& acAnchor, uint32_t aSlot) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->parentCell->IsFullyLoaded())
        return false;
    uint32_t rays = 0, blocked = 0, unrun = 0;
    const auto cSpot = CheckedPlacement::Beside(acAnchor, [&](const glm::vec3& acFrom, const glm::vec3& acTo)
        -> std::optional<CheckedPlacement::Hit> {
        const float cFrom[3]{acFrom.x, acFrom.y, acFrom.z};
        const float cTo[3]{acTo.x, acTo.y, acTo.z};
        ++rays;
        const auto cHit = GameRaycast::CastRay(cFrom, cTo);
        if (!cHit)
        {
            ++unrun;
            return std::nullopt;
        }
        blocked += cHit->Hit;
        return CheckedPlacement::Hit{cHit->Hit, {cHit->Point[0], cHit->Point[1], cHit->Point[2]},
                                    {cHit->Normal[0], cHit->Normal[1], cHit->Normal[2]}};
    }, aSlot);
    if (!cSpot)
    {
        // Not run: no physics world, the frame's picks spent (bhkWorld::PickObject 77860) or too many skipped hits.
        spdlog::info("PlacePlayerBeside: no spot beside ({:.0f}, {:.0f}, {:.0f}) after {} rays ({} hit, {} not run)", acAnchor.x,
                     acAnchor.y, acAnchor.z, rays, blocked, unrun);
        return false;
    }
    // Actor::SetPosition (37309): its controller warped there too, its velocity zeroed.
    pPlayer->SetPosition(NiPoint3(*cSpot), true);
    return true;
}

uint32_t SkyrimBridge::GetDifficulty() const noexcept
{
    return static_cast<uint32_t>(*Settings::GetDifficulty());
}

void SkyrimBridge::SetDifficulty(uint32_t aDifficulty) noexcept
{
    BridgeTrail::Record("SetDifficulty", aDifficulty);
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        pPlayer->SetDifficulty(static_cast<int32_t>(aDifficulty));
}

float SkyrimBridge::GetGreetDistance() const noexcept
{
    const float* pDist = Settings::GetGreetDistance();
    return pDist ? *pDist : 0.f;
}

void SkyrimBridge::SetGreetDistance(float aDistance) noexcept
{
    BridgeTrail::Record("SetGreetDistance", 0);
    float* pDist = Settings::GetGreetDistance();
    if (pDist)
        *pDist = aDistance;
}

uint16_t SkyrimBridge::GetPlayerLevel() const noexcept
{
    if (const PlayerCharacter* pPlayer = PlayerCharacter::Get())
        return pPlayer->GetLevel();
    return 0;
}

float SkyrimBridge::GetPlayerActorValue(uint32_t aIndex) const noexcept
{
    if (const PlayerCharacter* pPlayer = PlayerCharacter::Get())
        return pPlayer->GetActorValue(aIndex);
    return 0.f;
}

void SkyrimBridge::EquipSpell(uint32_t aSpellFormId, uint32_t aSlot) noexcept
{
    BridgeTrail::Record("EquipSpell", aSpellFormId, aSlot);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESForm* pSpell = TESForm::GetById(aSpellFormId);
    if (pPlayer && pSpell)
        ItemCalls::EquipSpell(*EquipManager::Get(), pPlayer, pSpell, aSlot);
}

void SkyrimBridge::EquipShout(uint32_t aShoutFormId) noexcept
{
    BridgeTrail::Record("EquipShout", aShoutFormId);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESForm* pShout = TESForm::GetById(aShoutFormId);
    if (pPlayer && pShout)
        ItemCalls::EquipShout(*EquipManager::Get(), pPlayer, pShout);
}

uint32_t SkyrimBridge::GetPlayerRaceFormId() const noexcept
{
    if (const PlayerCharacter* pPlayer = PlayerCharacter::Get())
        return pPlayer->race ? pPlayer->race->formID : 0;
    return 0;
}

bool SkyrimBridge::IsPlayerLoaded() const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    return pPlayer && pPlayer->GetNiNode() != nullptr;
}

bool SkyrimBridge::ConsumeTeleported() noexcept
{
    return TravelCalls::ConsumeTeleported();
}

float SkyrimBridge::GetPlayerHeading() const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    return pPlayer ? pPlayer->rotation.z : 0.f;
}

void SkyrimBridge::SetPlayerHeading(float aHeading) noexcept
{
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        WorldCalls::SetRotation(*pPlayer, pPlayer->rotation.x, 0.f, aHeading);
}

void SkyrimBridge::SetPassThrough(const std::vector<uint32_t>& acActorFormIds) noexcept
{
    PlayerCollision::SetPassThrough(std::vector<uint32_t>(acActorFormIds.begin(), acActorFormIds.end()));
}

void SkyrimBridge::StopTeleportEvents() noexcept
{
    TravelCalls::StopTeleportEvents();
}

void SkyrimBridge::ShowHudMessage(const std::string& aMessage) noexcept
{
    Utils::ShowHudMessage(std::string(aMessage));
}

// Worded as the engine's inventory notice (CommonLibSSE-NG SendHUDMessage::ShowInventoryChangeMessage).
void SkyrimBridge::ShowItemChangeMessage(uint32_t aItemFormId, int32_t aCount) noexcept
{
    POINTER_SKYRIMSE(Setting, s_added, 376348);   // sAddItemtoInventory
    POINTER_SKYRIMSE(Setting, s_removed, 376351); // sRemoveItemfromInventory
    const TESForm* pItem = TESForm::GetById(aItemFormId);
    const char* pName = pItem ? pItem->GetName() : nullptr;
    if (!pName || !aCount)
        return;
    const auto* pPhrase = reinterpret_cast<const char*>((aCount > 0 ? s_added.Get() : s_removed.Get())->data);
    const int64_t cCount = std::abs(static_cast<int64_t>(aCount));
    Utils::ShowHudMessage(cCount == 1 ? std::format("{} {}", pName, pPhrase) : std::format("{} ({}) {}", pName, cCount, pPhrase));
}

void SkyrimBridge::ShowEnemyHealth(const CopyActor& acActor) noexcept
{
    // Posts the HUD's enemy-meter message (HUDData type 8 with the actor's handle); the engine
    // sends it when the player's hit lowers an actor's health (38492). The meter shows the actor
    // if the player is its combat target or its health is damaged (EnemyHealth 51672).
    const Actor* pActor = GetActor(acActor.FormId());
    if (!pActor)
        return;
    ENGINE_FUNCTION(s_showEnemyHealth, 52844);
    const auto cHandle = pActor->GetHandle();
    s_showEnemyHealth(&cHandle);
}

Tints SkyrimBridge::GetPlayerFaceTints() const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return {};
    return GetActorFaceTints(pPlayer->formID);
}

uint32_t SkyrimBridge::GetPlayerParentCellFormId() const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell)
        return 0;
    return pPlayer->parentCell->formID;
}

void SkyrimBridge::HoldDeathControls(bool aHold) noexcept
{
    PartyNatives::HoldDeathControls(aHold);
}

bool SkyrimBridge::IsScriptCameraHeld() const noexcept
{
    return PartyNatives::ScriptControlsHeld();
}

void SkyrimBridge::KeepSpectatorView() noexcept
{
    if (PlayerCamera* pCamera = PlayerCamera::Get())
        pCamera->KeepSpectating();
}

void SkyrimBridge::SetSpectatorTarget(const CopyActor& acTarget) noexcept
{
    PlayerCamera* pCamera = PlayerCamera::Get();
    if (Actor* pWatched = GetActor(acTarget.FormId()); pCamera && pWatched)
        pCamera->Spectate(pWatched);
}

void SkyrimBridge::ClearSpectatorTarget() noexcept
{
    if (PlayerCamera* pCamera = PlayerCamera::Get())
        pCamera->Spectate(nullptr);
}

bool SkyrimBridge::OpenFollowerInventory(uint32_t aNpcFormId) noexcept { return FollowerTargets::OpenInventory(aNpcFormId); }
