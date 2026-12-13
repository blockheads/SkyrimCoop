#pragma once
#include <map>
#include <scenes/ScenePort.h>
#include <utility>

namespace Coop::Tests
{
struct FakeScenes final : ScenePort
{
    ScreenView view{.enabled = UINT32_MAX};
    std::vector<ScreenEffect> played;
    std::map<uint32_t, ImageTime> images; // A timed effect can end without a script calling Remove.
    unsigned imageStarts{};
    std::vector<SceneTarget> targets;
    std::vector<ScreenQuestion> shown;
    std::vector<ActionId> closed;
    std::vector<std::pair<WaitingStack, int32_t>> resumed;
    std::optional<ScreenAnswer> answer;
    bool refuse{}, busyPlayer{};
    unsigned attempts{};

    [[nodiscard]] std::optional<ImageTime> Image(uint32_t aForm) const override
    {
        if (const auto it = images.find(aForm); it != images.end())
            return it->second;
        return {};
    }
    [[nodiscard]] ScreenView Read() const override
    {
        return view;
    }

    ScenePlayer player{.cell = SubjectId{345}, .running = {.process = 1}};
    unsigned starts{}, stops{};
    [[nodiscard]] ScenePlayer Stage(const Location&) const override
    {
        auto result = player;
        result.driven = view.driven;
        result.idle = !result.running.form;
        return result;
    }
    std::optional<PackageSlot> StartPackage(uint32_t aForm) override
    {
        if (!view.driven || !player.running.process)
            return {};
        player.running.form = aForm;
        player.running.data = ++starts;
        return player.running;
    }
    void EndPackage(PackageSlot aSlot) override
    {
        if (player.running == aSlot)
        {
            player.running.form = 0;
            player.running.data = 0;
            ++stops;
        }
    }

    bool Play(const ScreenEffect& aEffect, const SceneTarget* apTarget) override
    {
        played.push_back(aEffect);
        switch (aEffect.op)
        {
        case ScreenOp::Image:
            if (aEffect.release)
                images.erase(aEffect.form);
            else
            {
                if (!aEffect.resume || !images.contains(aEffect.form))
                    ++imageStarts;
                images[aEffect.form].elapsed = aEffect.resume.value_or(0.f);
            }
            break;
        case ScreenOp::Controls:
            if (aEffect.release)
                view.enabled |= aEffect.flags;
            else
                view.enabled &= ~aEffect.flags;
            break;
        case ScreenOp::Camera:
            if (!apTarget)
                return false;
            targets.push_back(*apTarget);
            view.target = apTarget->copy     ? apTarget->copy->form
                          : apTarget->source ? apTarget->source->handle
                                             : apTarget->restore;
            break;
        case ScreenOp::Perspective:
            view.first = aEffect.flags != 0;
            break;
        case ScreenOp::Driven:
            if (busyPlayer)
                return false;
            view.driven = !aEffect.release;
            break;
        default:
            break;
        }
        return true;
    }

    bool Open(const ScreenQuestion& aBox) override
    {
        ++attempts;
        if (refuse)
            return false;
        shown.push_back(aBox);
        return true;
    }
    std::optional<ScreenAnswer> Poll() override
    {
        return std::exchange(answer, {});
    }
    void Close(ActionId aId) override
    {
        closed.push_back(aId);
    }
    void Resume(WaitingStack aStack, int32_t aAnswer) override
    {
        resumed.emplace_back(aStack, aAnswer);
    }
};
} // namespace Coop::Tests
