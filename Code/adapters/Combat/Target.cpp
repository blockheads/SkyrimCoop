#include <Actor.h>
#include <Combat/CombatController.h>
#include <Combat/CombatGroup.h>
#include <Combat/CombatTargetSelector.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/AI.h>
#include <Havok/Raycast.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Combat/Fighting.h>
#include <cmath>

namespace Coop::Native
{
void Fighting::Select(CombatTargetSelectorStandard* apSelector, uint32_t* apResult) const
{
    const auto view = Read();
    if (!view || view->opponents.empty() || !apResult || !*apResult || !m_canAct())
        return;
    const auto* controller = apSelector->pCombatController;
    if (!controller || !controller->pCombatGroup)
        return;
    auto* npc = controller->GetAttacker();
    const auto* actor = view->Find(npc);
    ENGINE_FUNCTION(scene, 37247);
    const Reference chosen(*apResult);
    const auto* original = view->Find(chosen.Get());
    if (!actor || !original)
        return;
    const auto it = view->opponents.find(actor->life.actor);
    const auto* enemy = it == view->opponents.end() ? nullptr : &it->second;
    const Retarget facts{actor->life,           actor->side,           original->side,
                         npc->VirtIsDead(false), scene(npc) != nullptr, (npc->actorState.flags1 >> 28) != 0};
    if (!CombatCallbacks::MayRetarget(facts, enemy))
        return;
    const Reference previous(controller->targetHandle);
    const auto* current = view->Find(previous.Get());
    const auto held = current ? current->life : ActorLife{};

    std::vector<CombatTarget> targets;
    {
        auto& group = *controller->pCombatGroup;
        const BSReadLockGuard guard(group.lock);
        targets.assign(group.targets.begin(), group.targets.end());
    }
    ENGINE_FUNCTION(valid, 47196);
    auto* zone = npc->GetLocationEncounterZone();
    std::vector<Candidate> candidates;
    for (const auto& target : targets)
    {
        const Reference ref(target.targetHandle);
        auto* player = ref.Get();
        const auto* row = view->Find(player);
        if (!row || !row->Player())
            continue;
        const float distance = std::hypot(player->position.x - npc->position.x, player->position.y - npc->position.y,
                                          player->position.z - npc->position.z);
        Candidate read{row->life,
                       distance,
                       (target.flags & CombatTarget::KNOWN) != 0,
                       (target.flags & CombatTarget::LOST) != 0,
                       static_cast<float>(target.detectLevel),
                       target.stealthPoints,
                       player->GetActorValue(ActorValueInfo::kInvisibility) > 0,
                       player->actorState.IsSneaking()};
        read.dead = row->dead || player->VirtIsDead(false);
        read.unavailable = !player->GetNiNode() || !valid(apSelector, npc, player, zone);
        if (CombatCallbacks::NeedsSight(read))
        {
            bool unused{};
            read.visible = npc->HasLineOfSight(player, unused) || GameRaycast::HasClearPath(npc, player);
        }
        candidates.push_back(read);
    }
    const auto result = CombatCallbacks::Select(*enemy, held, candidates, m_now.load(std::memory_order_relaxed));
    if (result == original->life || Read() != view)
        return;
    const auto selected = view->Resolve(result);
    if (result != ActorLife{} && !selected.Get())
        return;
    const auto handle = selected.Get() ? selected.Get()->GetHandle().handle.iBits : *TESObjectREFR::GetNullHandle();
    *apResult = handle;
    apSelector->hTarget.handle.iBits = handle;
}
} // namespace Coop::Native
