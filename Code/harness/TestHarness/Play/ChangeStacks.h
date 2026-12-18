#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>

namespace TestHarness
{
// change_log_reset's optional {"stacks": [form ids], "stack_flags": mask}: which AddChange calls keep their caller's
// stack. Off unless asked for. Pure: UnitTests.
struct ChangeStackFilter
{
    static constexpr size_t kForms = 16;
    std::array<uint32_t, kForms> forms{};
    size_t count{};
    uint32_t flags{};

    [[nodiscard]] bool Matches(uint32_t aForm, uint32_t aFlags) const noexcept
    {
        const auto end = std::next(forms.begin(), static_cast<std::ptrdiff_t>(count));
        return (aFlags & flags) != 0 && std::find(forms.begin(), end, aForm) != end;
    }
};

// nullopt with no error: no stacks asked for.
[[nodiscard]] inline std::optional<ChangeStackFilter> ParseChangeStacks(const nlohmann::json& acRequest,
                                                                       std::string& aError)
{
    if (!acRequest.is_object() || !acRequest.contains("stacks"))
        return std::nullopt;
    const auto& forms = acRequest.at("stacks");
    if (!forms.is_array() || forms.empty() || forms.size() > ChangeStackFilter::kForms)
    {
        aError = "stacks expects 1 to 16 form ids";
        return std::nullopt;
    }
    ChangeStackFilter filter;
    for (const auto& form : forms)
    {
        if (!form.is_number_integer() || form.get<int64_t>() <= 0 || form.get<int64_t>() > UINT32_MAX)
        {
            aError = "stacks expects form ids";
            return std::nullopt;
        }
        filter.forms[filter.count++] = form.get<uint32_t>();
    }
    filter.flags = 0xFFFFFFFF;
    if (acRequest.contains("stack_flags"))
    {
        const auto& mask = acRequest.at("stack_flags");
        if (!mask.is_number_integer() || mask.get<int64_t>() <= 0 || mask.get<int64_t>() > UINT32_MAX)
        {
            aError = "stack_flags expects a nonzero flag mask";
            return std::nullopt;
        }
        filter.flags = mask.get<uint32_t>();
    }
    return filter;
}

// A fixed store written from AddChange's threads: the first kCapacity hits are kept, the rest only counted.
template <class TEvent, size_t kCapacity> struct ChangeStackLog
{
    struct Slot
    {
        TEvent event{};
        std::atomic<bool> ready;
    };
    std::array<Slot, kCapacity> slots{};
    std::atomic<size_t> claimed;

    // Fills the next slot through aFill(TEvent&), or counts a drop when full.
    template <class F> bool Add(const F& aFill) noexcept
    {
        const auto index = claimed.fetch_add(1, std::memory_order_relaxed);
        if (index >= kCapacity)
            return false;
        auto& slot = slots[index];
        aFill(slot.event);
        slot.ready.store(true, std::memory_order_release);
        return true;
    }
    // Each completely written event, in claim order.
    template <class F> void ForEach(const F& aVisit) const
    {
        const auto count = std::min(claimed.load(std::memory_order_relaxed), kCapacity);
        for (size_t i = 0; i < count; ++i)
            if (slots[i].ready.load(std::memory_order_acquire))
                aVisit(slots[i].event);
    }
    [[nodiscard]] size_t Dropped() const noexcept
    {
        const auto all = claimed.load(std::memory_order_relaxed);
        return all > kCapacity ? all - kCapacity : 0;
    }
};
} // namespace TestHarness
