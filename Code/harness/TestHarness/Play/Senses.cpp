#include <AI/AIProcess.h>
#include <Combat/CombatManager.h>
#include <Crime.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <TestHarness/Play/Senses.h>
#include <adapters/Actors/Reference.h>
#include <nlohmann/json.hpp>

namespace TestHarness
{
namespace
{
Coop::Native::Reference Resolve(uint32_t aForm)
{
    auto* actor = aForm ? Cast<Actor>(TESForm::GetById(aForm)) : PlayerCharacter::Get();
    if (!actor || actor->IsDeleted())
        return {};
    return {actor->GetHandle().handle.iBits, actor, actor->formID};
}
} // namespace

nlohmann::json Senses(uint32_t aActor, uint32_t aTarget, bool aQueryEye)
{
    const auto source = Resolve(aActor);
    const auto target = Resolve(aTarget);
    auto* actor = source.Get();
    auto* player = PlayerCharacter::Get();
    if (!actor || !target.Get() || !player)
        return {{"ok", false}, {"error", "Missing actor or target"}};
    nlohmann::json result{{"ok", true},
                          {"actor", actor->formID},
                          {"target", target.Get()->formID},
                          {"noise", actor->iActionValue},
                          {"noise_timer", actor->fTimerOnAction},
                          {"sneaking", actor->actorState.IsSneaking()},
                          {"sneak", actor->GetActorValue(ActorValueInfo::kSneak)},
                          {"movement_noise", actor->GetActorValue(ActorValueInfo::kMovementNoiseMult)},
                          {"invisibility", actor->GetActorValue(ActorValueInfo::kInvisibility)}};
    if (player->pSkills && *player->pSkills)
        result["local_sneak_xp"] = player->GetSkillExperience(Skills::kSneak);
    auto* high = actor->currentProcess ? actor->currentProcess->highProcess : nullptr;
    if (high)
    {
        result["head_slots"] = high->GetHeadTrackTargets();
        ENGINE_FUNCTION(light, 39509);
        result["process_light"] = light(actor->currentProcess);
        // 39763 reads the existing knowledge without requesting or refreshing a pass.
        ENGINE_FUNCTION(find, 39763);
        const auto* known = find(high, target.Get());
        if (known && known->State)
            result["detection"] = {{"level", known->State->Level},
                                   {"seen", known->State->Seen},
                                   {"los", known->State->LineOfSight}};
    }
    if (aQueryEye && ProcessLists::Get())
    {
        // 41408 can queue detection on the host. Only ask when explicitly requested.
        uint32_t seeing{};
        const auto level = ProcessLists::Get()->RequestHighestDetectionLevelAgainstActor(player, seeing);
        result["local_eye"] = {{"level", level}, {"seeing", seeing}, {"combat", player->IsInCombat()}};
        POINTER_SKYRIMSE(CombatManager*, manager, 405246);
        ENGINE_FUNCTION(lowest, 46877);
        if (*manager.Get())
            result["local_eye"]["stealth"] = lowest(*manager.Get(), player);
    }
    return result;
}
} // namespace TestHarness
