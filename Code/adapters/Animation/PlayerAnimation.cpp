#include <Havok/BShkbAnimationGraph.h>
#include <Misc/BSFixedString.h>
#include <PlayerCharacter.h>
#include <adapters/Animation/PlayerAnimation.h>
#include <adapters/Inventory/PlacedItems.h>

namespace Coop::Native
{
std::shared_ptr<PlayerAnimation::Channel> PlayerAnimation::Find(const BShkbAnimationGraph* apGraph) const
{
    if (!apGraph || !apGraph->holder || apGraph->holder->formType != Actor::Type)
        return {};
    if (const auto view = m_channels.load())
        for (const auto& channel : *view)
        {
            const auto& [key, holder, graph] = channel->binding;
            if (graph->address == apGraph && holder == apGraph->holder && key.form == apGraph->holder->formID &&
                !graph->retired.load())
                return channel;
        }
    return {};
}

std::shared_ptr<PlayerAnimation::Channel> PlayerAnimation::Find(WorldId aWorld, ActorLife aBody) const
{
    if (const auto view = m_channels.load())
        for (const auto& channel : *view)
        {
            const auto& key = channel->binding.key;
            if (key.world == aWorld && key.body == aBody && !channel->binding.graph->retired.load())
                return channel;
        }
    return {};
}

std::vector<GraphRecording> PlayerAnimation::Collect(WorldId aWorld, ActorLife aPlayer, uint64_t aNow)
{
    auto view = std::make_shared<View>();
    std::shared_ptr<Channel> owner;
    auto* player =
        aPlayer.actor != SubjectId{} && aPlayer.life != LifeId{} && InWorld() ? PlayerCharacter::Get() : nullptr;
    const auto* model = player ? player->GetNiNode() : nullptr;
    // Graph zero is third person even when the owner's camera is in first person.
    const void* manager{};
    if (const auto* graph = model ? player->GraphKey(0, &manager) : nullptr)
    {
        owner = Find(aWorld, aPlayer);
        if (!owner || owner->binding.graph->address != graph || owner->model != model ||
            owner->binding.graph->manager != manager || owner->binding.holder != player)
        {
            const auto generation = ++m_generation;
            const ActorKey key{aWorld, aPlayer, player->formID, generation, generation, generation};
            owner = std::make_shared<Channel>(CopyGraph{key, player, std::make_shared<GraphLifetime>(manager, graph)});
            owner->model = model;
            owner->recorder = std::make_unique<GraphRecorder>(key);
        }
        owner->tick.store(aNow);
        view->push_back(owner);
    }
    for (const auto& binding : m_copies.Graphs())
    {
        const auto& key = binding.key;
        auto channel = Find(key.world, key.body);
        if (!channel || channel->binding.key != key)
            channel = std::make_shared<Channel>(binding);
        view->push_back(std::move(channel));
    }
    m_channels.store(std::move(view));
    return owner ? owner->recorder->Drain() : std::vector<GraphRecording>{};
}

std::optional<NativeGraph> PlayerAnimation::ObserveGraph(WorldId aWorld, ActorLife aBody) const
{
    if (const auto channel = Find(aWorld, aBody))
        return NativeGraph{channel->binding.key, channel->project.load()};
    return {};
}

void PlayerAnimation::RequestPoint(const ActorKey& aActor)
{
    const auto channel = Find(aActor.world, aActor.body);
    if (channel && channel->binding.key == aActor && channel->recorder)
        channel->recorder->RequestPoint();
}

void PlayerAnimation::Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob)
{
    const auto& key = aActor.Key();
    const auto channel = Find(key.world, key.body);
    if (channel && channel->binding.key == key && !channel->recorder)
        channel->replay.store(std::move(aJob));
}

void PlayerAnimation::Load(Actor* apActor, const void* apManager, uint32_t aSlot, const BSFixedString* apEvent)
{
    if (!apEvent || !apEvent->data || !*apEvent->data || (aSlot != 3 && aSlot != 4 && aSlot != 47))
        return;
    if (apActor)
    {
        if (apActor->formID != 0x14)
            return;
        apManager = apActor->GraphManagerKey();
    }
    if (!apManager)
        return;
    const ClipSet clip{static_cast<uint8_t>(aSlot), apEvent->data};
    {
        const std::lock_guard guard(m_lock);
        m_held[apManager][clip.slot] = clip.event;
    }
    if (const auto view = m_channels.load())
        for (const auto& channel : *view)
            if (channel->recorder && channel->binding.graph->manager == apManager &&
                !channel->binding.graph->retired.load())
                channel->recorder->Load(clip);
}

void PlayerAnimation::Forget(const void* apManager)
{
    if (const auto view = m_channels.load())
        for (const auto& channel : *view)
            if (channel->binding.graph->manager == apManager)
                channel->binding.graph->retired.store(true);
    const std::lock_guard guard(m_lock);
    m_held.erase(apManager);
}

std::vector<ClipSet> PlayerAnimation::Held(const void* apManager) const
{
    const std::lock_guard guard(m_lock);
    std::vector<ClipSet> result;
    if (const auto it = m_held.find(apManager); it != m_held.end())
        for (const auto& [slot, event] : it->second)
            result.push_back({slot, event});
    return result;
}
} // namespace Coop::Native
