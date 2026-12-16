#pragma once
#include <Values/WorldCommand.h>
#include <inventory/InventoryTypes.h>
#include <optional>
#include <party/ActivityTypes.h>
#include <string_view>
#include <utility>
#include <world/ObjectTypes.h>

namespace Coop
{
// No command means Skyrim executes the operation here, including player and private quest commands.
[[nodiscard]] std::optional<WorldCommand> ConsoleEdit(std::string_view aFunction, std::string_view aLine,
                                                     uint32_t aTarget);
[[nodiscard]] bool NativePlacement(bool aHost, bool aLeveledNpc);
[[nodiscard]] bool MayEdit(PlayerId aSender, const ActorFacts& aPlayer, const WorldCommand& aCommand);

enum class WorldCommandStep : uint8_t
{
    Ignore,
    Place,
    Edit
};
struct WorldPlacement
{
    uint8_t npcs{};
    std::optional<GroundStack> drop;
};
[[nodiscard]] bool DiscardPlacement(ObjectId aId, ObjectAddress aCreated, ObjectAddress aTarget);
[[nodiscard]] std::optional<ObjectReport> DisablePlacement(ObjectId aId, const std::optional<ObjectFacts>& aHere);
[[nodiscard]] WorldCommandStep PlanWorldCommand(const WorldCommand& aCommand,
                                                const std::pair<ActorLife, PlayerId>* apPlayer);
[[nodiscard]] WorldPlacement PlaceCommand(const WorldCommand& aCommand, const std::optional<SpawnPoint>& aPoint);
[[nodiscard]] std::optional<ObjectReport> EditCommand(const WorldCommand& aCommand,
                                                      const std::optional<ObjectFacts>& aHere);
} // namespace Coop
