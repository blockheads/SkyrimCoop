#include <Play/Inputs.h>
#include <Play/Online.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/ItemFixture.h>
#include <TestHarness/Play/ItemStacks.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Saves/Progress.h>
#include <game/GameInput.h>

namespace TestHarness
{
namespace
{
using Items::Failure;
using Items::Json;
namespace Native = Coop::Native;

bool ValidNumbers(const Json& aRequest)
{
    for (const auto* field : {"object", "item", "form", "index", "actor", "set"})
        if (const auto it = aRequest.find(field); it != aRequest.end() &&
            (!it->is_number_integer() || it->get<uint64_t>() > UINT32_MAX))
            return false;
    return true;
}

Json Skill(const Json& aRequest)
{
    const auto index = aRequest.value("index", UINT32_MAX);
    if (index >= ActorValueInfo::kActorValueCount)
        return Failure("invalid actor value index");
    if (aRequest.contains("actor"))
    {
        const auto* actor = Cast<Actor>(TESForm::GetById(aRequest.value("actor", 0u)));
        if (!actor || actor->IsDeleted())
            return Failure("no such actor");
        return {{"ok", true}, {"level", actor->GetActorValue(index)}};
    }
    const auto* player = PlayerCharacter::Get();
    if (!player || !player->pSkills || !*player->pSkills)
        return Failure("player skills unavailable");
    const auto skill = Skills::GetSkillFromActorValue(static_cast<int32_t>(index));
    return {{"ok", true}, {"level", player->GetActorValue(index)}, {"experience", player->GetSkillExperience(skill)}};
}

bool CanChange(const std::shared_ptr<Coop::GameInput>& aInput)
{
    return aInput ? aInput->CanControl() : !Coop::LocalPlay::Active() && !Coop::Runtime::OnlineBusy();
}

Json Trainings(const Json& aRequest)
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return Failure("player unavailable");
    if (aRequest.contains("set"))
    {
        if (!CanChange(Coop::Runtime::ActionInput()))
            return Failure("player cannot act");
        player->skillTrainingsThisLevel = aRequest.value("set", 0u);
        Native::SignalProgress();
    }
    return {{"ok", true}, {"count", player->skillTrainingsThisLevel}};
}
} // namespace

std::optional<nlohmann::json> ItemFixture(std::string_view aCommand, const Json& aRequest)
{
    const bool inspect = aCommand == "item_count" || aCommand == "item_stacks" || aCommand == "stack_extras" ||
                         aCommand == "container_items";
    if (!inspect && aCommand != "recipe" && aCommand != "skill" && aCommand != "trainings")
        return {};
    if (!ValidNumbers(aRequest))
        return Failure("expected unsigned form numbers and counts");
    if (aCommand == "skill")
        return Skill(aRequest);
    if (aCommand == "trainings")
        return Trainings(aRequest);
    if (aCommand == "recipe")
        return Items::Recipe(aRequest.value("form", 0u));
    if (Native::ReadingMenu())
        return Failure("inventory reader busy");
    return Items::Inspect(aCommand, aRequest);
}
} // namespace TestHarness
