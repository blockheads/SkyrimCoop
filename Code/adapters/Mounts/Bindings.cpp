#include <NoCopyMove.h>
#include <adapters/Mounts/NativeRide.h>

#include <Animation/BSAnimationGraphChannel.h>
#include <BSAnimationGraphManager.h>
#include <MountInteraction.h>
#include <NetImmerse/NiAVObject.h>
#include <ScopedSet.h>
#include <algorithm>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
// A retirement needs a quiescent boundary after unlink. Neither update job visits the actor registry.
std::atomic<uint32_t> s_readers;
// No writes in animation and controller hooks until a co-op seat owns native resources.
std::atomic<uint32_t> s_installations;
std::atomic<const NiRTTI*> s_syncType;
struct SeatCall
{
    NO_COPY_MOVE(SeatCall);
    SeatCall()
    {
        ++s_readers;
    }
    ~SeatCall()
    {
        Riding::Done();
    }
};
thread_local Installation* s_installing;

struct ControllerBinding
{
    NiAVObject* root;
    NiTimeController* controller;

    [[nodiscard]] bool Present() const
    {
        for (auto* current = root->controllers; current; current = current->next)
            if (current == controller)
                return true;
        return false;
    }
};

using Channels = GameArray<BSAnimationGraphChannel*>;
struct BoundGraphs
{
    BoundGraphs(BSAnimationGraphManager* apHorse, BSAnimationGraphManager* apRider, Channels* apChannels)
        : horse(apHorse), rider(apRider)
    {
        InterlockedIncrement(&horse->refCount);
        InterlockedIncrement(&rider->refCount);
        // 40354 can clear the interaction's channel array even on a different pair of managers.
        for (uint32_t i = 0; i < apChannels->length; ++i)
        {
            auto* channel = (*apChannels)[i];
            if (channel)
                InterlockedIncrement(reinterpret_cast<volatile LONG*>(&channel->refCount));
            channels.push_back(channel);
        }
    }
    NO_COPY_MOVE(BoundGraphs);
    ~BoundGraphs()
    {
        for (auto* channel : channels)
            if (channel && InterlockedDecrement(reinterpret_cast<volatile LONG*>(&channel->refCount)) == 0)
                delete channel;
        rider->Release();
        horse->Release();
    }

    void Unbind()
    {
        if (!bound.exchange(false))
            return;
        Channels copy;
        copy.data = channels.data();
        copy.length = static_cast<uint32_t>(channels.size());
        copy.capacity = copy.length;
        auto* dependent = rider;
        ENGINE_FUNCTION(detach, 63367);
        // Returns false when the dependent is already absent.
        detach(horse, &dependent, &copy);
    }

    BSAnimationGraphManager* horse;
    BSAnimationGraphManager* rider;
    std::vector<BSAnimationGraphChannel*> channels;
    std::atomic<bool> bound{true};
};
} // namespace

struct Installation
{
    Installation(const std::shared_ptr<NativeLink>& aLink, const MountNodes& aNodes)
        : link(aLink), seat{aLink->id, aNodes}
    {
        ++s_installations;
    }
    NO_COPY_MOVE(Installation);
    ~Installation()
    {
        for (const auto& binding : controllers)
        {
            binding.controller->DecRef();
            binding.root->DecRef();
        }
        --s_installations;
    }

    void Unbind()
    {
        if (graphs)
            graphs->Unbind();
    }

    void Release()
    {
        if (retired)
            return;
        ENGINE_FUNCTION(remove, 70517);
        for (const auto& binding : controllers)
            if (binding.Present())
                remove(binding.root, binding.controller);
        retired = true;
    }

    std::shared_ptr<NativeLink> link;
    Saddle seat;
    std::vector<ControllerBinding> controllers;
    std::unique_ptr<BoundGraphs> graphs;
    bool retired{};
};

bool Riding::Read()
{
    if (s_installations.load(std::memory_order_relaxed) == 0)
        return false;
    ++s_readers;
    return true;
}

void Riding::Done()
{
    --s_readers;
}

bool Riding::IsSyncController(NiTimeController& aController)
{
    const auto* type = s_syncType.load();
    return type && aController.GetRTTI() == type;
}

void Riding::Controller(const uint32_t* apRider, const uint32_t* apHorse, NiAVObject* apRoot,
                        NiTimeController* apController)
{
    // Learn the native type at 20319 even when no recorded interaction owns this installation.
    if (apController)
        s_syncType.store(apController->GetRTTI());
    if (!s_installing || !apRoot || !apController || !apRider || !apHorse ||
        *apRider != s_installing->link->rider.handle || *apHorse != s_installing->link->horse.handle)
        return;
    apRoot->IncRef();
    apController->IncRef();
    s_installing->controllers.push_back({apRoot, apController});
}

void Riding::Graphs(BSAnimationGraphManager* apHorse, BSAnimationGraphManager** apRider, Channels* apChannels,
                    bool aAttached)
{
    if (!apHorse || !apRider || !*apRider || !apChannels)
        return;
    if (aAttached)
    {
        if (s_installing && apChannels == &static_cast<MountInteraction*>(s_installing->link->native.get())->channels)
            s_installing->graphs = std::make_unique<BoundGraphs>(apHorse, *apRider, apChannels);
        return;
    }
    const auto clear = [&](const Installation& aSeat) {
        const auto& pair = aSeat.graphs;
        // The engine searches the horse's dependents by manager, even with a different channel buffer.
        if (pair && pair->horse == apHorse && pair->rider == *apRider)
            pair->bound = false;
    };
    if (s_installing)
        clear(*s_installing);
    if (const auto state = g_riding.load())
    {
        const std::lock_guard guard(state->lock);
        for (const auto& seat : state->seats)
            clear(*seat);
    }
}

uint32_t Riding::SeatRider(RefrInteraction* apLink, Actor** apRider, Actor** apHorse,
                           Engine::SignatureOf<40358>* apOriginal)
{
    const SeatCall call;
    const auto state = g_riding.load();
    const auto link = state ? state->Find(apLink) : nullptr;
    std::shared_ptr<Installation> seat;
    if (link)
    {
        const auto frame = state->frame.Read();
        link->pending = true;
        const auto* rider = frame ? frame->Find(link->id.rider) : nullptr;
        const auto* horse = frame ? frame->Find(link->id.horse) : nullptr;
        if (!frame || frame->world != link->id.world || state->closing || link->detached || !apRider || !apHorse ||
            !rider || !horse || rider->identity != *apRider || horse->identity != *apHorse ||
            rider->handle != link->rider.handle || horse->handle != link->horse.handle ||
            *apRider != link->rider.identity || *apHorse != link->horse.identity || !link->references->Matches(*link) ||
            (link->driver && HeldBy(*apHorse) != link->driver))
        {
            link->pending = false;
            return 2; // Retired queued seat, the same failure as a missing reference in 40358.
        }
        seat = std::make_shared<Installation>(link, MountNodes{rider->key, horse->key});
    }
    const ScopedSet capture(s_installing, seat.get());
    const auto result = apOriginal(apLink, apRider, apHorse);
    if (seat && (seat->graphs || !seat->controllers.empty()))
    {
        const std::lock_guard guard(state->lock);
        state->seats.push_back(std::move(seat));
    }
    if (link)
        link->pending = false;
    return result;
}

uint32_t Riding::SeatResult(RefrInteraction* apLink, bool aQueued, Engine::SignatureOf<40353>* apOriginal)
{
    const auto state = g_riding.load();
    const auto link = state ? state->Find(apLink) : nullptr;
    // A direct 40358 clears pending even if it returns 1. Only the deferred path enqueued work.
    if (link)
        link->pending = true;
    const auto result = apOriginal(apLink);
    if (link && (aQueued || result != 1))
        link->pending = result == 1 && !link->detached;
    return result;
}

namespace
{
auto SeatsOf(RideState& aState)
{
    const std::lock_guard guard(aState.lock);
    return aState.seats;
}
} // namespace

void RideState::Bindings(SeatView& aView, WorldId aWorld, ActorLife aRider, ActorLife aHorse)
{
    for (const auto& row : SeatsOf(*this))
    {
        const auto& id = row->seat.link;
        if (row->retired || id.world != aWorld || id.rider != aRider || id.horse != aHorse)
            continue;
        if (row->graphs && row->graphs->bound)
            aView.graph = row->seat;
        if (std::ranges::any_of(row->controllers, &ControllerBinding::Present))
            aView.controller = row->seat;
    }
}

void Riding::UnbindGraph(const Saddle& aSeat)
{
    for (const auto& row : SeatsOf(*m_state))
        if (row->seat == aSeat)
            row->Unbind();
}

void Riding::ReleaseController(const Saddle& aSeat)
{
    for (const auto& row : SeatsOf(*m_state))
        if (row->seat == aSeat)
            row->Release();
}

uint32_t Riding::Readers(const Saddle& aSeat) const
{
    const std::lock_guard guard(m_state->lock);
    for (const auto& row : m_state->seats)
        if (row->seat == aSeat)
            return s_readers.load();
    return 0;
}

void RideState::Reap()
{
    // Detached inside quick seating or before the next observation. The feature may never have seen this seat.
    const auto retained = SeatsOf(*this);
    for (const auto& row : retained)
        if (row->link->detached)
        {
            row->Unbind();
            row->Release();
        }
    std::vector<std::shared_ptr<NativeLink>> old;
    const std::lock_guard guard(lock);
    if (!s_readers.load())
        std::erase_if(seats, [](const auto& aRow) { return aRow->retired; });
    std::erase_if(links, [&](const auto& aEntry) {
        if (!aEntry.second->detached)
            return false;
        old.push_back(aEntry.second);
        return true;
    });
}

void Riding::DrainReaders()
{
    if (!m_state || m_state->closing.exchange(true))
        return;
    {
        const std::lock_guard guard(m_state->lock);
        if (m_state->links.empty() && m_state->seats.empty() && !s_readers.load())
            return;
    }
    // A 40358 callback can still be building an installation. Keep both its actors and
    // the original managers alive. No worker waits for the frame thread or vice versa.
    m_retiring.push_back(m_state);
    if (!FinishRetirements())
        spdlog::info("Holding retired seats until the running animation jobs finish");
}

bool Riding::FinishRetirements()
{
    if (m_retiring.empty())
        return true;
    if (s_readers.load())
        return false;
    for (const auto& state : m_retiring)
        for (const auto& row : SeatsOf(*state))
        {
            row->Unbind();
            row->Release();
        }

    // A job entering during unlink can only use the old seat until it returns.
    if (s_readers.load())
        return false;
    m_retiring.clear();
    return true;
}
} // namespace Coop::Native
