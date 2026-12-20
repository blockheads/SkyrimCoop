#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Magic.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <RefrInteraction.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Travel/PlayerTravel.h>
#include <array>
#include <atomic>
#include <spdlog/spdlog.h>
#include <string_view>

namespace Coop::Native
{
namespace
{
std::atomic<uint64_t> s_absolute{}, s_marker{}, s_mover{}, s_recalls{};

// A follower asks again every 100 ms, so each answer is logged when it changes. Frame thread only.
enum class MoveAnswer : uint8_t
{
    None,
    NotReady,
    Unavailable,
    Replaced,
    Elsewhere,
    Issued
};
constexpr std::array<std::string_view, 6> kMoveAnswers{"none",     "not ready", "unavailable",
                                                       "replaced", "elsewhere", "issued"};
struct MoveNote
{
    MoveAnswer answer{};
    uint32_t space{};
    SubjectId cell{};
    bool operator==(const MoveNote&) const = default;
};
MoveNote s_followed, s_aligned;

void Note(MoveNote& aLast, std::string_view aStep, MoveAnswer aAnswer, const Destination& aTarget)
{
    const MoveNote note{aAnswer, aTarget.space, aTarget.place.cell};
    if (note == aLast && aAnswer != MoveAnswer::Issued)
        return;
    aLast = note;
    spdlog::debug("Travel {} to space {:08X} cell {:08X}: {}", aStep, aTarget.space,
                  static_cast<uint64_t>(aTarget.place.cell), kMoveAnswers[static_cast<size_t>(aAnswer)]);
}

MoveAttempt Followed(MoveAnswer aAnswer, const Destination& aTarget, MoveAttempt aAttempt = {})
{
    Note(s_followed, "follow", aAnswer, aTarget);
    return aAttempt;
}

Destination Target(const TESWorldSpace* apSpace, const TESObjectCELL* apCell, const NiPoint3& aAt,
                   const NiPoint3& aAngle)
{
    return {apSpace ? apSpace->formID : 0,
            {SubjectId{apCell ? apCell->formID : 0}, aAt.x, aAt.y, aAt.z, aAngle.z, aAngle.x}};
}

TESObjectCELL* Resolve(const Destination& aTarget, TravelCell aGrid)
{
    if (aTarget.space)
    {
        auto* form = TESForm::GetById(aTarget.space);
        if (!form || form->formType != FormType::WorldSpace || form->IsDeleted() || form->IsTemporary())
            return nullptr;
        auto* space = static_cast<TESWorldSpace*>(form);
        auto* cell = space->LoadCell(aGrid.x, aGrid.y);
        TravelCell found;
        if (cell && cell->worldspace == space && !cell->IsDeleted() && cell->GetGrid(found.x, found.y) &&
            found == aGrid)
            return cell;
        return nullptr;
    }
    if (aTarget.place.cell >= SubjectId{0xff000000})
        return nullptr;
    auto* form = TESForm::GetById(static_cast<uint32_t>(aTarget.place.cell));
    if (!form || form->formType != FormType::Cell || form->IsDeleted())
        return nullptr;
    auto* cell = static_cast<TESObjectCELL*>(form);
    return cell->IsInterior() ? cell : nullptr;
}
} // namespace

void CountIgnored(IgnoredMove aWhy)
{
    switch (aWhy)
    {
    case IgnoredMove::Absolute:
        ++s_absolute;
        break;
    case IgnoredMove::Marker:
        ++s_marker;
        break;
    case IgnoredMove::Mover:
        ++s_mover;
        break;
    }
}

MoveIssues ReadMoveIssues()
{
    return {s_absolute.load(), s_marker.load(), s_mover.load(), s_recalls.load()};
}

void PlayerTravel::MissingDestination(const Destination& aTarget)
{
    ++s_recalls;
    spdlog::warn("Script move to space {:08X} cell {:08X} unavailable, requesting return to host", aTarget.space,
                 static_cast<uint64_t>(aTarget.place.cell));
}

std::optional<QueuedMove> QueuedTravel(const PlayerCharacter& aPlayer)
{
    const auto& queued = aPlayer.queuedTarget;
    if (!queued.Valid)
        return {};
    ENGINE_FUNCTION(door, 17927);
    const auto marker = queued.FastTravelMarker;
    if (marker && marker != *TESObjectREFR::GetNullHandle())
        return QueuedMove{{}, marker};
    return QueuedMove{Target(queued.World, queued.Interior, queued.Position, queued.Angle), 0,
                      queued.Arrival == door.Get()};
}

void CancelTravel(PlayerCharacter& aPlayer)
{
    // Reset only the move matched at entry, including the two handles and autosave default (40438).
    auto& queued = aPlayer.queuedTarget;
    queued = {};
    queued.Position = NiPoint3(glm::vec3(0.f));
    queued.Angle = NiPoint3(glm::vec3(0.f));
    queued.FastTravelMarker = queued.Furniture = *TESObjectREFR::GetNullHandle();
    queued.AutoSave = true;
}

void PlayerTravel::CancelIfQueued(const QueuedMove& aMove)
{
    if (auto* player = PlayerCharacter::Get(); player && QueuedTravel(*player) == aMove)
        CancelTravel(*player);
}

std::optional<Destination> PlayerTravel::Here() const
{
    const auto* player = PlayerCharacter::Get();
    if (!player || !player->parentCell || !player->parentCell->IsFullyLoaded())
        return {};
    const auto* cell = player->parentCell;
    auto result = Target(cell->IsInterior() ? nullptr : cell->worldspace, cell, player->position, player->rotation);
    if (auto at = m_actors.ReadPlayerPlace())
        result.place = *at;
    else
        result.place.cell = PlaceKey(*player);
    if (result.place.cell == SubjectId{})
        return {};
    return result;
}

Landscape PlayerTravel::Loaded() const
{
    Landscape result;
    const auto* world = TES::Get();
    const auto* player = PlayerCharacter::Get();
    const auto* space = player ? player->GetWorldSpace() : nullptr;
    if (!world || !space)
        return result;
    result.space = space->formID;
    for (const auto* cell : world->AttachedCells())
    {
        TravelCell grid;
        if (cell->worldspace == space && cell->GetGrid(grid.x, grid.y))
            result.cells.push_back(grid);
    }
    return result;
}

std::optional<Destination> PlayerTravel::Marker(uint32_t aHandle) const
{
    ENGINE_FUNCTION(lookup, 17201);
    TESObjectREFR* marker{};
    lookup(aHandle, marker);
    if (!marker)
        return {};
    std::optional<Destination> result;
    if (!marker->IsDeleted())
        result = Target(marker->GetWorldSpace(), marker->GetParentCellEx(), marker->position, marker->rotation);
    marker->handleRefObject.DecRefHandle();
    return result;
}

std::optional<TravelConditions> PlayerTravel::Conditions() const
{
    auto* player = PlayerCharacter::Get();
    auto* lists = ProcessLists::Get();
    if (!player || !player->parentCell || !lists)
        return {};
    // 55481 queries the same permission the map uses, with the query flag set.
    ENGINE_FUNCTION(allowed, 40444);
    ENGINE_FUNCTION(hostile, 41402);
    ENGINE_FUNCTION(encumbered, 37453);
    ENGINE_FUNCTION(damage, 34520);
    ENGINE_FUNCTION(airborne, 37243);
    TravelConditions facts;
    facts.combat = player->IsFlaggedInCombat() || player->IsInCombat();
    facts.allowed = allowed(player, true);
    if (!facts.allowed)
    {
        facts.enemies = hostile(lists, nullptr);
        facts.encumbered = encumbered(player);
        facts.damage = damage(&player->magicTarget);
        facts.airborne = airborne(player);
    }
    return facts;
}

MoveAttempt PlayerTravel::Follow(const Destination& aTarget, TravelCell aCell)
{
    auto* player = PlayerCharacter::Get();
    if (!player || player->queuedTarget.Valid || !player->parentCell || !player->parentCell->IsFullyLoaded())
        return Followed(MoveAnswer::NotReady, aTarget);
    auto* cell = Resolve(aTarget, aCell);
    if (player != PlayerCharacter::Get() || player->queuedTarget.Valid)
        return Followed(MoveAnswer::NotReady, aTarget);
    if (!cell)
        return Followed(MoveAnswer::Unavailable, aTarget, {.unavailable = true});
    const auto& at = aTarget.place;
    const auto* space = cell->worldspace;
    player->MoveTo(cell, NiPoint3(glm::vec3(at.x, at.y, at.z)));
    if (player != PlayerCharacter::Get())
        return Followed(MoveAnswer::NotReady, aTarget);
    // 56626 copies the player's old rotation. Replace it only on this exact queued MoveTo.
    auto& move = player->queuedTarget;
    if (!move.Valid)
        return Followed(MoveAnswer::Unavailable, aTarget, {.unavailable = true});
    if (move.Arrival || move.Position.x != at.x || move.Position.y != at.y || move.Position.z != at.z ||
        (aTarget.space ? move.World != space : move.Interior != cell))
        return Followed(MoveAnswer::Replaced, aTarget);
    move.Angle.z = at.yaw;
    move.Angle.x = at.pitch;
    return Followed(MoveAnswer::Issued, aTarget, {QueuedTravel(*player)});
}

bool PlayerTravel::Riding() const
{
    const auto* player = PlayerCharacter::Get();
    return player && player->GetRiddenMount();
}

bool PlayerTravel::Align(const Destination& aTarget)
{
    const auto here = Here();
    if (!here || here->space != aTarget.space || (!here->space && here->place.cell != aTarget.place.cell))
    {
        Note(s_aligned, "align", MoveAnswer::Elsewhere, aTarget);
        return false;
    }
    auto point = aTarget.place;
    point.cell = here->place.cell;
    const auto placed = m_actors.PlacePlayer(point);
    Note(s_aligned, "align",
         placed == PlacementPort::Result::Issued        ? MoveAnswer::Issued
         : placed == PlacementPort::Result::Unavailable ? MoveAnswer::Unavailable
                                                        : MoveAnswer::NotReady,
         aTarget);
    return placed == PlacementPort::Result::Issued;
}

void PlayerTravel::Departing(const TravelSignal& aSignal)
{
    // 40445 handles the native leader. A MoveTo follower carries only its own driver's horse.
    auto* player = PlayerCharacter::Get();
    if (aSignal.leading || !player || !player->GetRiddenMount())
        return;
    auto* cell = Resolve(aSignal.target, aSignal.grid);
    // Resolving the exterior can load a cell. Reacquire the interaction afterwards.
    if (!cell || player != PlayerCharacter::Get())
        return;
    const auto* link = player->GetOwnInteraction();
    if (!link)
        return;
    const Reference mount(link->targetHandle);
    auto* horse = mount.Get();
    if (!horse || !horse->IsMount() || horse->IsDead() || horse->GetOwnInteraction() != link ||
        player->GetRiddenMount() != horse)
        return;
    const auto& at = aSignal.target.place;
    horse->MoveTo(cell, NiPoint3(glm::vec3(at.x, at.y, at.z)));
}

void PlayerTravel::Arriving(const Destination& aTarget)
{
    m_actors.PlayerArrived(aTarget.place);
}
} // namespace Coop::Native
