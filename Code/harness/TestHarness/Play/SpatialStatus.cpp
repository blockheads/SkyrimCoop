#include <Forms/TESPackage.h>
#include <Functions/Conditions.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/SpatialStatus.h>
#include <copy/CopyTypes.h>
#include <nlohmann/json.hpp>

namespace TestHarness
{
nlohmann::json PackageCondition(uint32_t aActor)
{
    const auto view = Coop::LocalPlay::ActorStatus();
    auto* player = PlayerCharacter::Get();
    auto* npc = Cast<Actor>(TESForm::GetById(aActor));
    auto* package = Cast<TESPackage>(TESForm::GetById(0x10fe01)); // WIAdditem03Say
    if (!view || view->host != view->here || !player || !npc || npc->IsDeleted() || !package)
        return {{"ok", true}, {"ready", false}};
    const auto* item = package->packConditions.pHead;
    if (!item || item->next || item->function != 1 || item->runOn != TESConditionItem::RunOn::kSubject ||
        item->flags.global || item->flags.usesAliases || item->flags.usePackData || item->flags.swapTarget ||
        item->params[0] != player || item->flags.opCode != 4 || item->comparison.value != 750.f)
        return {{"ok", false}, {"error", "WIAdditem03Say no longer has its single vanilla GetDistance condition"}};

    ENGINE_FUNCTION(distance, 19823);
    ENGINE_FUNCTION(evaluate, 29889);
    nlohmann::json guests = nlohmann::json::array();
    for (const auto& [id, row] : view->actors)
        if (id != view->local.actor && row.record.player && row.binding && row.ready && !row.record.actor.state.dead)
        {
            auto* actor = Cast<Actor>(TESForm::GetById(row.binding->form));
            if (actor && actor != player && !actor->IsDeleted())
                guests.push_back({{"actor", row.binding->form}, {"distance", distance(npc, actor, true, false)}});
        }
    ConditionCheckParams params{npc};
    const bool inRange = evaluate(&package->packConditions, params);
    auto opposite = *item;
    opposite.flags.opCode = 3;
    const TESCondition inverse{&opposite};
    return {{"ok", true}, {"ready", !guests.empty()}, {"package", package->formID},
            {"host", distance(npc, player, true, false)}, {"guests", guests},
            {"near", inRange}, {"far", evaluate(&inverse, params)}};
}
} // namespace TestHarness
