#pragma once
#include <fake/FakePlayback.h>
#include <functional>
#include <game/GameInput.h>
#include <memory>
#include <travel/TravelGate.h>
#include <travel/TravelPort.h>
#include <utility>

namespace Coop::Tests
{
struct FakeTravel final : TravelPort, TravelCompanions
{
    explicit FakeTravel(FakePlayback& aPlayback) : playback(aPlayback)
    {
    }
    FakePlayback& playback;
    uint32_t space{};
    Landscape grid;
    std::optional<TravelConditions> conditions{TravelConditions{}};
    std::map<uint32_t, Destination> markers;
    float skippedHours{};
    std::optional<QueuedMove> queue;
    std::optional<Destination> landing;
    std::vector<Destination> follows;
    std::vector<Destination> arrivals;
    std::vector<TravelSignal> signals;
    std::function<void(const TravelSignal&)> onDepart;
    std::function<bool()> riding;
    mutable unsigned checks{}, gridReads{};
    unsigned nativeMoves{}, cancelled{}, alignments{}, fallbacks{};
    std::optional<Destination> missing;
    bool loading{}, unavailable{}, menu{}, dialogue{};
    // The native move loaded its cell: references there set their 3D.
    std::function<void(const Destination&)> onLoaded;

    void Stand(const Destination& aAt)
    {
        space = aAt.space;
        playback.player = aAt.place;
    }

    std::optional<Destination> Here() const override
    {
        if (!playback.player || unavailable)
            return {};
        return Destination{space, *playback.player};
    }
    Landscape Loaded() const override
    {
        ++gridReads;
        return grid;
    }
    std::optional<Destination> Marker(uint32_t aHandle) const override
    {
        if (const auto it = markers.find(aHandle); it != markers.end())
            return it->second;
        return {};
    }
    std::optional<TravelConditions> Conditions() const override
    {
        ++checks;
        return conditions;
    }
    MoveAttempt Follow(const Destination& aTarget, TravelCell) override
    {
        if (queue || unavailable)
            return {};
        if (missing == aTarget)
            return {.unavailable = true};
        follows.push_back(aTarget);
        queue = QueuedMove{aTarget};
        return {queue};
    }
    void MissingDestination(const Destination&) override
    {
        ++fallbacks;
    }
    bool Riding() const override
    {
        return riding && riding();
    }
    bool Align(const Destination& aTarget) override
    {
        if (queue || unavailable || Riding())
            return false;
        ++alignments;
        Stand(aTarget);
        return true;
    }
    void Departing(const TravelSignal& aSignal) override
    {
        signals.push_back(aSignal);
        if (onDepart)
            onDepart(aSignal);
    }
    void CancelIfQueued(const QueuedMove& aMove) override
    {
        if (aMove == queue)
        {
            ++cancelled;
            queue.reset();
        }
    }
    void Arriving(const Destination& aTarget) override
    {
        arrivals.push_back(aTarget);
    }

    // Like the plugin's 40438 hook: it finds the gate through an input that can act, else the move runs untracked.
    void Process(const std::shared_ptr<GameInput>& aInput)
    {
        if (const auto gate = aInput && aInput->CanAct() ? aInput->travel.load() : nullptr)
            return Process(*gate);
        if (!queue || loading)
            return;
        Stand(queue->marker ? markers.at(queue->marker) : queue->target);
        queue.reset();
        ++nativeMoves;
    }

    // Like 40438, the game consumes only its latest queued target. A native move can finish on a later frame.
    void Process(TravelGate& aGate)
    {
        if (!queue)
            return;
        auto pass = aGate.Before(*queue);
        if (pass.step == TravelGate::Step::Wait)
            return;
        if (pass.step == TravelGate::Step::Cancel)
        {
            ++cancelled;
            queue.reset();
            return;
        }
        if (loading)
            return;
        auto target = queue->marker ? markers.at(queue->marker) : queue->target;
        queue.reset();
        if (landing)
            target = *std::exchange(landing, {});
        Stand(target);
        menu = dialogue = false;
        ++nativeMoves;
        if (onLoaded)
            onLoaded(target);
        pass.hours = skippedHours;
        aGate.Moved(pass);
    }
};
} // namespace Coop::Tests
