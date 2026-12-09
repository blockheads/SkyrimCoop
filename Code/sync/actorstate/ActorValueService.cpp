#include <actorstate/ActorValueService.h>
#include <GameClock.h>
#include <animation/ActionClaims.h>
#include <Messages/ActorStateMessages.h>
#include <Messages/CharacterMessages.h>
#include <core/World.h>
#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <core/RemoteComponent.h>
#include <actorstate/ActorValuesComponent.h>
#include <core/SessionIds.h>

#include <core/UpdateEvent.h>
#include <characters/ActorRemovedEvent.h>
#include <core/ConnectedEvent.h>
#include <core/DisconnectedEvent.h>
#include <actorstate/HealthChangeEvent.h>
#include <characters/ActorValueChangeEvent.h>
#include <characters/ActorDeathChangeEvent.h>
#include <characters/ReferenceLoadedEvent.h>
#include <actorstate/DeathActions.h>
#include <characters/ActorPools.h>


#include <ports/IActorBridge.h>
#include <core/Profile.h>
#include <core/Counters.h>

ActorValueService::ActorValueService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
    , m_actorBridge(aWorld.ctx().at<IActorBridge&>())
{
    m_world.on_construct<LocalComponent>().connect<&ActorValueService::OnLocalComponentAdded>(this);
    m_dispatcher.sink<DisconnectedEvent>().connect<&ActorValueService::OnDisconnected>(this);
    m_dispatcher.sink<ActorRemovedEvent>().connect<&ActorValueService::OnActorRemoved>(this);
    m_dispatcher.sink<UpdateEvent>().connect<&ActorValueService::OnUpdate>(this);
    m_dispatcher.sink<NotifyActorValueChanges>().connect<&ActorValueService::OnActorValueChanges>(this);
    m_dispatcher.sink<NotifyActorMaxValueChanges>().connect<&ActorValueService::OnActorMaxValueChanges>(this);
    m_dispatcher.sink<HealthChangeEvent>().connect<&ActorValueService::OnHealthChange>(this);
    m_dispatcher.sink<NotifyHealthChangeBroadcast>().connect<&ActorValueService::OnHealthChangeBroadcast>(this);
    m_dispatcher.sink<NotifyDeathStateChange>().connect<&ActorValueService::OnDeathStateChange>(this);
    m_dispatcher.sink<ActorValueChangeEvent>().connect<&ActorValueService::OnValueChanged>(this);
    m_dispatcher.sink<ActorDeathChangeEvent>().connect<&ActorValueService::OnDeathChanged>(this);
    m_dispatcher.sink<DeathActionReplayedEvent>().connect<&ActorValueService::OnDeathActionReplayed>(this);
    m_dispatcher.sink<ReferenceLoadedEvent>().connect<&ActorValueService::OnReferenceLoaded>(this);
    m_dispatcher.sink<NotifyCharacterSpawn>().connect<&ActorValueService::OnSpawn>(this);
    m_dispatcher.sink<NotifyRemoveCharacter>().connect<&ActorValueService::OnRemove>(this);
}

void ActorValueService::CreateActorValuesComponent(const entt::entity aEntity, uint32_t aFormId) noexcept
{
    auto& actorValuesComponent = m_world.emplace_or_replace<ActorValuesComponent>(aEntity);

    const uint32_t cCount = m_actorBridge.GetActorValueCount();
    for (uint32_t i = 0; i < cCount; i++)
    {
        const float value = m_actorBridge.GetActorValue(aFormId, i);
        actorValuesComponent.CurrentActorValues.ActorValuesList.insert({i, value});
        const float maxValue = m_actorBridge.GetActorPermanentValue(aFormId, i);
        actorValuesComponent.CurrentActorValues.ActorMaxValuesList.insert({i, maxValue});
        if (ActorPools::IsPool(i))
            actorValuesComponent.CurrentActorValues.ActorTemporaryValuesList[i] = m_actorBridge.GetActorTemporaryValue(aFormId, i);
    }
}

void ActorValueService::OnLocalComponentAdded(entt::registry& aRegistry, const entt::entity aEntity) noexcept
{
    const auto& formIdComponent = aRegistry.get<FormIdComponent>(aEntity);
    const uint32_t formId = formIdComponent.Id;

    if (m_actorBridge.ActorExists(formId))
    {
        CreateActorValuesComponent(aEntity, formId);
        aRegistry.get<ActorValuesComponent>(aEntity).IsDead = m_actorBridge.IsActorDead(formId);
    }
}

void ActorValueService::OnDisconnected(const DisconnectedEvent& /*acEvent*/) noexcept
{
    m_world.clear<ActorValuesComponent>();
    m_smallHealthChanges.clear();
    m_heldBlows.clear();
    m_changedValues.clear();
    m_changedDeaths.clear();
    m_copyDeathStates.clear();
    m_resurrections.clear();
    m_reanimations.clear();
    m_replayedDeaths.clear();
    m_copyValues.clear();
    m_copyPoolsPending.clear();
}

void ActorValueService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    const uint32_t formId = acEvent.FormId;
    m_changedValues.erase(formId);
    m_changedDeaths.erase(formId);
    m_replayedDeaths.erase(formId);
    m_resurrections.erase(formId);
    m_reanimations.erase(formId);

    if (const auto cEntity = m_world.GetActorIndex().ByForm(formId); cEntity != entt::null)
        m_world.remove<ActorValuesComponent>(cEntity);
}

void ActorValueService::OnUpdate(const UpdateEvent&) noexcept
{
    PROFILE_ZONE("ActorValueService::OnUpdate");
    RunHeldBlows();
    RunSmallHealthUpdates();
    BroadcastActorValues();
    RunPoolUpdates();
    RunDeathStateUpdates();
    ApplyCopyPools();
}

void ActorValueService::OnValueChanged(const ActorValueChangeEvent& acEvent) noexcept
{
    m_changedValues[acEvent.FormId].insert(acEvent.Value);
    if (const auto cCopy = m_world.GetActorIndex().ByForm<RemoteComponent>(acEvent.FormId); cCopy != entt::null)
        if (const uint32_t cId = m_world.get<RemoteComponent>(cCopy).Id; m_copyValues.contains(cId))
            m_copyPoolsPending.insert(cId);
}

void ActorValueService::OnDeathChanged(const ActorDeathChangeEvent& acEvent) noexcept
{
    m_changedDeaths[acEvent.FormId] |= acEvent.Final;
    if (acEvent.Resurrected)
        m_resurrections[acEvent.FormId] = acEvent.ActionTick;
    if (acEvent.Reanimated)
        m_reanimations.insert(acEvent.FormId);
}

void ActorValueService::OnDeathActionReplayed(const DeathActionReplayedEvent& acEvent) noexcept
{
    m_replayedDeaths[acEvent.FormId] = acEvent.Tick;
    const auto cCopy = m_world.GetActorIndex().ByForm<RemoteComponent>(acEvent.FormId);
    if (cCopy == entt::null)
        return;
    const uint32_t cId = m_world.get<RemoteComponent>(cCopy).Id;
    const auto it = m_copyDeathStates.find(cId);
    if (it != m_copyDeathStates.end() && !it->second.IsDead && (!it->second.ActionTick || *it->second.ActionTick < acEvent.Tick))
        m_copyDeathStates.erase(it);
    ApplyDeathState(cId);
}

void ActorValueService::OnReferenceLoaded(const ReferenceLoadedEvent& acEvent) noexcept
{
    const auto cCopy = m_world.GetActorIndex().ByForm<RemoteComponent>(acEvent.FormId);
    if (cCopy == entt::null)
        return;
    const uint32_t cId = m_world.get<RemoteComponent>(cCopy).Id;
    if (m_copyValues.contains(cId))
        m_copyPoolsPending.insert(cId);
    ApplyDeathState(cId);
}

void ActorValueService::OnSpawn(const NotifyCharacterSpawn& acMessage) noexcept
{
    m_copyValues[acMessage.SessionId] = acMessage.InitialActorValues;
    m_copyPoolsPending.insert(acMessage.SessionId);
}

void ActorValueService::OnRemove(const NotifyRemoveCharacter& acMessage) noexcept
{
    m_replayedDeaths.erase(Utils::GetFormIdBySessionId(acMessage.SessionId));
    m_copyDeathStates.erase(acMessage.SessionId);
    m_copyValues.erase(acMessage.SessionId);
    m_copyPoolsPending.erase(acMessage.SessionId);
}

void ActorValueService::BroadcastActorValues() noexcept
{
    auto changes = std::exchange(m_changedValues, {});
    if (!m_transport.IsConnected())
        return;
    for (auto&& [cEntity, form, local, cached] : m_world.view<FormIdComponent, LocalComponent, ActorValuesComponent>().each())
    {
        const auto it = changes.find(form.Id);
        if (it == changes.end() || !m_actorBridge.ActorExists(form.Id))
            continue;
        RequestActorValueChanges current;
        RequestActorMaxValueChanges maximum;
        current.Id = maximum.Id = local.Id;
        for (const uint32_t cIndex : it->second)
        {
            if (cIndex >= m_actorBridge.GetActorValueCount() ||
                (m_actorBridge.IsOtherPlayer(form.Id) && cIndex == kDragonSouls))
                continue;
            // Continuous pools go with their tick; their maxima still follow writes.
            if (!ActorPools::IsPool(cIndex))
            {
                const float cValue = m_actorBridge.GetActorValue(form.Id, cIndex);
                auto& last = cached.CurrentActorValues.ActorValuesList[cIndex];
                if (cValue != last)
                {
                    last = cValue;
                    current.Values[cIndex] = cValue;
                }
            }
            const float cMax = m_actorBridge.GetActorPermanentValue(form.Id, cIndex);
            auto& lastMax = cached.CurrentActorValues.ActorMaxValuesList[cIndex];
            if (cMax != lastMax)
            {
                lastMax = cMax;
                maximum.Values[cIndex] = cMax;
            }
        }
        if (!current.Values.empty())
            m_transport.Send(current);
        if (!maximum.Values.empty())
            m_transport.Send(maximum);
    }
}

void ActorValueService::OnHealthChange(const HealthChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    const auto& actors = m_world.GetActorIndex();
    const auto cHittee = actors.ByForm(acEvent.HitteeId);
    if (cHittee == entt::null)
    {
        spdlog::warn("Health change event form id component not found, form id: {:X}", acEvent.HitteeId);
        return;
    }

    // Our own actors' health reaches everyone through RunPoolUpdates. Only a hit on an actor
    // someone else owns is sent: as a request the server forwards to that owner.
    if (m_world.all_of<LocalComponent>(cHittee))
        return;

    std::optional<uint32_t> sessionIdRes = Utils::GetSessionId(cHittee);
    if (!sessionIdRes.has_value())
    {
        spdlog::error("{}: failed to find session id", __FUNCTION__);
        return;
    }

    uint32_t sessionId = sessionIdRes.value();

    if (acEvent.DeltaHealth > -1.0f && acEvent.DeltaHealth < 1.0f)
    {
        if (m_smallHealthChanges.find(sessionId) == m_smallHealthChanges.end())
            m_smallHealthChanges[sessionId] = acEvent.DeltaHealth;
        else
            m_smallHealthChanges[sessionId] += acEvent.DeltaHealth;
        return;
    }

    RequestHealthChangeBroadcast requestHealthChange;
    requestHealthChange.Id = sessionId;
    requestHealthChange.DeltaHealth = acEvent.DeltaHealth;
    if (acEvent.AttackerId)
    {
        if (const auto cAttacker = actors.ByForm(acEvent.AttackerId); cAttacker != entt::null)
            if (const auto cAttackerSessionId = Utils::GetSessionId(cAttacker))
            {
                requestHealthChange.HasAttacker = true;
                requestHealthChange.AttackerId = *cAttackerSessionId;
            }
    }

    m_transport.Send(requestHealthChange);
    // The damage this game asked owners for, in hundredths: a scenario checks a hit lands once (friendly_fire).
    if (acEvent.DeltaHealth < 0.f)
        COUNT("health asked", -acEvent.DeltaHealth * 100.f);

    spdlog::debug("Sent out delta health through collection: {:X}:{:f}", sessionId, acEvent.DeltaHealth);
}

void ActorValueService::RunSmallHealthUpdates() noexcept
{
    if (!m_smallHealthChanges.empty())
    {
        for (auto& value : m_smallHealthChanges)
        {
            RequestHealthChangeBroadcast requestHealthChange;
            requestHealthChange.Id = value.first;
            requestHealthChange.DeltaHealth = value.second;

            m_transport.Send(requestHealthChange);

            spdlog::debug("Sent out delta health for the frame, {:X}:{:f}", value.first, value.second);
        }

        m_smallHealthChanges.clear();
    }
}

// Direct authority: the owner's health, magicka and stamina are the truth (copies neither spend nor
// regenerate). Send each within 100ms of a change.
void ActorValueService::RunPoolUpdates() noexcept
{
    if (!m_transport.IsConnected())
        return;

    const auto now = GameClock::Now();
    if (now - m_lastPoolSend < 100ms)
        return;
    m_lastPoolSend = now;

    const auto view = m_world.view<FormIdComponent, LocalComponent, ActorValuesComponent>();
    for (const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        if (!m_actorBridge.ActorExists(cFormId))
            continue;

        auto& snapshot = view.get<ActorValuesComponent>(entity).CurrentActorValues;
        auto& values = snapshot.ActorValuesList;
        RequestActorValueChanges request;
        for (const uint32_t cIndex : ActorPools::kAll)
        {
            const float cValue = m_actorBridge.GetActorValue(cFormId, cIndex);
            const float cTemporary = m_actorBridge.GetActorTemporaryValue(cFormId, cIndex);
            if (snapshot.ActorTemporaryValuesList[cIndex] != cTemporary)
            {
                snapshot.ActorTemporaryValuesList[cIndex] = cTemporary;
                request.TemporaryValues[cIndex] = cTemporary;
            }
            if (values[cIndex] != cValue)
            {
                values[cIndex] = cValue;
                request.Values[cIndex] = cValue;
            }
        }
        if (request.Values.empty() && request.TemporaryValues.empty())
            continue;

        request.Id = view.get<LocalComponent>(entity).Id;
        m_transport.Send(request);
    }
}

void ActorValueService::RunDeathStateUpdates() noexcept
{
    const auto changes = std::exchange(m_changedDeaths, {});
    const auto resurrections = std::exchange(m_resurrections, {});
    const auto reanimations = std::exchange(m_reanimations, {});
    if (!m_transport.IsConnected())
        return;
    for (auto&& [cEntity, form, local, cached] : m_world.view<FormIdComponent, LocalComponent, ActorValuesComponent>().each())
    {
        const auto it = changes.find(form.Id);
        if (it == changes.end() || !m_actorBridge.ActorExists(form.Id))
            continue;
        const bool cDead = m_actorBridge.IsActorDead(form.Id);
        // Reanimated in the update it died in (38820 at once, no ragdoll): alive both times, its death action still out.
        const bool cReanimated = !cDead && reanimations.contains(form.Id);
        if (cached.IsDead == cDead && !resurrections.contains(form.Id) && !cReanimated)
            continue;
        const auto cAction = m_actorBridge.GetActorLatestAnimation(form.Id);
        const bool cHasAction = cDead && cAction.ActionId && DeathActions::IsDying(cAction.State1);
        // A dying event can precede the action: without one, wait for the engine's final death event.
        if (cDead && !cHasAction && !it->second)
            continue;
        cached.IsDead = cDead;
        if (cDead)
            cached.DeathActionTick = cHasAction ? std::optional<uint64_t>{cAction.Tick} : std::nullopt;
        else if (const auto resurrected = resurrections.find(form.Id); resurrected != resurrections.end() && resurrected->second)
            cached.DeathActionTick = resurrected->second;
        else if (cReanimated && cAction.ActionId)
            cached.DeathActionTick = cAction.Tick; // at or after its death action: a later replay keeps the correction
        RequestDeathStateChange request;
        request.Id = local.Id;
        request.IsDead = cDead;
        request.DeathActionTick = cached.DeathActionTick;
        request.Reanimated = cReanimated;
        if (const uint32_t cKiller = cDead ? m_actorBridge.GetKillerFormId(form.Id) : 0)
            request.KillerId = Utils::GetSessionIdByFormId(cKiller).value_or(0);
        m_transport.Send(request);
    }
    for (auto&& [cEntity, form, copy] : m_world.view<FormIdComponent, RemoteComponent>().each())
        if (changes.contains(form.Id))
            ApplyDeathState(copy.Id);
}

void ActorValueService::OnHealthChangeBroadcast(const NotifyHealthChangeBroadcast& acMessage) noexcept
{
    const uint32_t formId = Utils::GetFormIdBySessionId(acMessage.Id);
    if (formId == 0)
    {
        spdlog::error("{}: could not find actor session id {:X}", __FUNCTION__, acMessage.Id);
        return;
    }

    // The host only forwards hits to the actor's owner; never apply one to a copy.
    const auto cOwn = m_actorBridge.Own(formId);
    if (!cOwn)
    {
        spdlog::debug("Forwarded hit on {:X}: not this game's actor, dropped", formId);
        return;
    }

    // A claimed kill move's blow: held until its pair plays here or ends (RunHeldBlows).
    if (acMessage.DeltaHealth < 0.f && acMessage.HasAttacker && m_world.GetActionClaims().Holds(acMessage.AttackerId, acMessage.Id, Payloads::Claim::kKillMove))
    {
        m_heldBlows.push_back(acMessage);
        return;
    }
    ApplyForwardedHit(acMessage, *cOwn);
}

void ActorValueService::RunHeldBlows() noexcept
{
    std::erase_if(m_heldBlows, [this](const NotifyHealthChangeBroadcast& acBlow) {
        const uint32_t cFormId = Utils::GetFormIdBySessionId(acBlow.Id);
        if (!cFormId)
            return true;
        // In the attacker's own pair here (its killer, 38613), not its own yielded clip: the pair's clip kills.
        const auto cState = m_actorBridge.GetActorStateFields(cFormId);
        if (cState.InKillMove && cState.KillerFormId && cState.KillerFormId == Utils::GetFormIdBySessionId(acBlow.AttackerId))
        {
            spdlog::debug("Forwarded hit on {:X}: its claimed kill move's blow, dropped (the pair's clip kills)", cFormId);
            return true;
        }
        if (m_world.GetActionClaims().Holds(acBlow.AttackerId, acBlow.Id, Payloads::Claim::kKillMove))
            return false;
        // The pair ended without playing here: a plain hit, if the actor is still this game's.
        if (const auto cOwn = m_actorBridge.Own(cFormId))
            ApplyForwardedHit(acBlow, *cOwn);
        else
            spdlog::warn("Held blow on {:X}: no longer this game's actor, dropped", cFormId);
        return true;
    });
}

void ActorValueService::ApplyForwardedHit(const NotifyHealthChangeBroadcast& acMessage, const OwnedActor& acOwn) const noexcept
{
    const uint32_t cFormId = acOwn.FormId();
    const uint32_t cAttackerFormId = acMessage.HasAttacker ? Utils::GetFormIdBySessionId(acMessage.AttackerId) : 0;
    if (acMessage.DeltaHealth < 0.f)
    {
        // As the engine's own hit takes it: its death rules, death animation and kill credit.
        if (!m_actorBridge.DamageActorHealth(acOwn, cAttackerFormId, -acMessage.DeltaHealth))
        {
            spdlog::debug("Forwarded hit on {:X} by {:X} not applied (gone, or held by a kill move)", cFormId, cAttackerFormId);
            return;
        }
    }
    else
    {
        // kHealth = 24 (ActorValueInfo::kHealth)
        const float cNewHealth = m_actorBridge.GetActorValue(cFormId, 24) + acMessage.DeltaHealth;
        m_actorBridge.ForceActorValue(cFormId, 2 /* ForceMode::DAMAGE */, 24, cNewHealth);
    }
    spdlog::debug("Applied forwarded hit on {:X}: delta {:f}, health now {:f}, attacker {:X}", cFormId, acMessage.DeltaHealth,
                  m_actorBridge.GetActorValue(cFormId, 24), cAttackerFormId);

    // A player is a person: a teammate's hit turns no one on the attacker (friendly-fire.md).
    if (cAttackerFormId && cFormId != 0x14 && acMessage.DeltaHealth < 0.f && m_actorBridge.GetActorValue(cFormId, 24) > 0.f)
    {
        // The hit happened in the attacker's game: react here as if it had landed here.
        m_actorBridge.ReactToAttack(acOwn, cAttackerFormId);
    }
}

void ActorValueService::OnActorValueChanges(const NotifyActorValueChanges& acMessage) noexcept
{
    for (const auto& [key, value] : acMessage.Values)
        if (key != kDragonSouls)
        {
            m_copyValues[acMessage.Id].ActorValuesList[key] = value;
            if (ActorPools::IsPool(key))
                m_copyPoolsPending.insert(acMessage.Id);
        }
    for (const auto& [cIndex, cValue] : acMessage.TemporaryValues)
        if (ActorPools::IsPool(cIndex))
        {
            m_copyValues[acMessage.Id].ActorTemporaryValuesList[cIndex] = cValue;
            m_copyPoolsPending.insert(acMessage.Id);
        }
    const auto cCopy = m_world.GetActorIndex().BySession<FormIdComponent, RemoteComponent>(acMessage.Id);
    if (cCopy == entt::null)
        return;

    const uint32_t formId = m_world.get<FormIdComponent>(cCopy).Id;

    const auto cCopyActor = m_actorBridge.Copy(formId);
    if (!cCopyActor)
    {
        if (m_actorBridge.ActorExists(formId))
            spdlog::debug("Actor values for {:X}: not a copy here, not applied", formId);
        return;
    }

    for (const auto& [key, value] : acMessage.Values)
    {
        if (key == kDragonSouls)
            continue;

        spdlog::debug("Actor value update, server ID: {:X}, key: {}, value: {}", acMessage.Id, key, value);

        if (key == 26 /* kStamina */ || key == 25 /* kMagicka */ || key == 24 /* kHealth */)
        {
            // The owner's value as is: a copy is in deferred kill (HookUpdateAI), its death is its owner's.
            continue;
        }
        m_actorBridge.SetActorValue(*cCopyActor, key, value);
    }
}

void ActorValueService::OnActorMaxValueChanges(const NotifyActorMaxValueChanges& acMessage) noexcept
{
    for (const auto& [key, value] : acMessage.Values)
        if (key != kDragonSouls)
        {
            m_copyValues[acMessage.Id].ActorMaxValuesList[key] = value;
            if (ActorPools::IsPool(key))
                m_copyPoolsPending.insert(acMessage.Id);
        }
    const auto cCopy = m_world.GetActorIndex().BySession<FormIdComponent, RemoteComponent>(acMessage.Id);
    if (cCopy == entt::null)
        return;

    const uint32_t formId = m_world.get<FormIdComponent>(cCopy).Id;

    if (!m_actorBridge.ActorExists(formId))
        return;

    for (const auto& [key, value] : acMessage.Values)
    {
        if (key == kDragonSouls)
            continue;

        spdlog::debug("Actor max value update, server ID: {:X}, key: {}, value: {}", acMessage.Id, key, value);

        if (!ActorPools::IsPool(key))
            m_actorBridge.ForceActorValue(formId, ActorPools::kPermanent, key, value);
    }
}

void ActorValueService::RestoreCopyValues(uint32_t aSessionId) noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aSessionId);
    const auto it = m_copyValues.find(aSessionId);
    if (it == m_copyValues.end())
        return;
    if (const auto cCopy = m_actorBridge.Copy(cFormId))
        m_actorBridge.SetActorValues(*cCopy, it->second);
}

void ActorValueService::ApplyCopyPools() noexcept
{
    const auto pending = std::exchange(m_copyPoolsPending, {});
    for (const uint32_t cId : pending)
    {
        const uint32_t cFormId = Utils::GetFormIdBySessionId(cId);
        const auto it = m_copyValues.find(cId);
        if (it == m_copyValues.end() || !cFormId || !m_actorBridge.ActorExists(cFormId) || !m_actorBridge.IsActorCopy(cFormId))
            continue;
        ActorPools::Restore(it->second,
            [&](uint32_t aIndex) { return m_actorBridge.GetActorValue(cFormId, aIndex); },
            [&](uint32_t aIndex) { return m_actorBridge.GetActorTemporaryValue(cFormId, aIndex); },
            [&](int32_t aMode, uint32_t aIndex, float aTarget) { m_actorBridge.ForceActorValue(cFormId, aMode, aIndex, aTarget); });
    }
}

void ActorValueService::OnDeathStateChange(const NotifyDeathStateChange& acMessage) noexcept
{
    if (!acMessage.IsDead)
        if (const auto it = m_copyValues.find(acMessage.Id); it != m_copyValues.end())
            if (const auto health = it->second.ActorValuesList.find(24); health != it->second.ActorValuesList.end() && health->second <= 0.f)
                it->second.ActorValuesList.erase(health);
    m_copyDeathStates[acMessage.Id] = {acMessage.IsDead, acMessage.DeathActionTick, acMessage.Reanimated, acMessage.KillerId};
    // Its killer first: the copy may die by its owner's death action before this state applies (Actor::CopyKiller).
    if (const uint32_t cFormId = Utils::GetFormIdBySessionId(acMessage.Id); acMessage.IsDead && acMessage.KillerId && cFormId)
        if (const auto cCopy = m_actorBridge.Copy(cFormId); cCopy && !m_actorBridge.IsActorDead(cFormId))
            m_actorBridge.CopyFollowKiller(*cCopy, Utils::GetFormIdBySessionId(acMessage.KillerId));
    ApplyDeathState(acMessage.Id);
}

void ActorValueService::ApplyDeathState(uint32_t aSessionId) noexcept
{
    const auto it = m_copyDeathStates.find(aSessionId);
    if (it == m_copyDeathStates.end())
        return;
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aSessionId);
    const auto& cDesired = it->second;
    if (!cFormId || !m_actorBridge.ActorExists(cFormId))
        return;
    const auto cCopy = m_actorBridge.Copy(cFormId);
    if (!cCopy || (!cDesired.IsDead && m_actorBridge.IsOtherPlayer(cFormId)))
    {
        m_copyDeathStates.erase(it);
        return;
    }
    if (m_actorBridge.IsActorDead(cFormId) == cDesired.IsDead)
        return;
    if (cDesired.IsDead && cDesired.ActionTick)
    {
        const auto replay = m_replayedDeaths.find(cFormId);
        if (replay == m_replayedDeaths.end() || replay->second < *cDesired.ActionTick)
            return;
    }
    if (cDesired.IsDead)
        m_actorBridge.KillActor(*cCopy);
    else if (cDesired.Reanimated)
        m_actorBridge.ReanimateActor(*cCopy); // its graph already plays the owner's get-up: no Resurrect reset
    else
    {
        m_actorBridge.ResurrectActor(*cCopy);
        if (!m_actorBridge.IsActorDead(cFormId))
            m_actorBridge.ResumeActorAnimation(*cCopy);
    }
}
