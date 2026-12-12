#include <Forms/TESForm.h>
#include <Functions/Forms.h>
#include <Hooks/Detour.h>
#include <TestHarness/Play/ChangeCounts.h>
#include <TestHarness/Play/StoryProbes.h>
#include <array>
#include <chrono>
#include <memory>
#include <string>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

struct Key
{
    std::atomic<uint64_t> key{};
};

struct Bucket : Key
{
    std::atomic<uint64_t> recorded{}, declined{};
    std::array<std::atomic<uint32_t>, 4> samples{};
};

// AddChange runs on workers, often under engine locks. Bound probing even for a full table.
template <class T, size_t N> T* Claim(std::array<T, N>& aTable, uint64_t aKey)
{
    const uint64_t hash = aKey * 0xff51afd7ed558ccdULL;
    size_t slot = (hash ^ (hash >> 33)) % N;
    for (size_t i = 0; i < 64; ++i, slot = (slot + 1) % N)
    {
        auto& row = aTable[slot];
        auto old = row.key.load(std::memory_order_relaxed);
        if (old == 0 && row.key.compare_exchange_strong(old, aKey, std::memory_order_relaxed))
            return &row;
        if (old == aKey)
            return &row;
    }
    return nullptr;
}

struct Window
{
    std::array<Bucket, 4096> buckets{};
    std::array<Key, 65536> forms{};
    std::atomic<bool> full{};
    Clock::time_point start{Clock::now()};
};

std::atomic<std::shared_ptr<Window>> s_window;
std::atomic<ChangeObserver>* s_slot{};

void Record(const TESForm* apForm, uint32_t aFlags, bool aForced, bool aRecorded)
{
    const auto window = s_window.load();
    if (!window || !apForm)
        return;
    const auto id = apForm->formID;
    const auto type = static_cast<uint64_t>(apForm->formType);
    const auto key = type | (uint64_t{aFlags} << 8) | (uint64_t{aForced} << 40);
    if (auto* row = Claim(window->buckets, key + 1))
    {
        auto& count = aRecorded ? row->recorded : row->declined;
        count.fetch_add(1, std::memory_order_relaxed);
        for (auto& sample : row->samples)
        {
            auto old = sample.load(std::memory_order_relaxed);
            if (old == 0 && sample.compare_exchange_strong(old, id, std::memory_order_relaxed))
                break;
            if (old == id)
                break;
        }
    }
    else
        window->full.store(true);
    if (aRecorded && id && !Claim(window->forms, (type << 32) | id))
        window->full.store(true);
}
} // namespace

void ConnectChangeLog(std::atomic<ChangeObserver>& aSlot)
{
    s_slot = &aSlot;
}

namespace ChangeCounts
{
Json Reset()
{
    if (!s_slot || !Hooks::Detour<14607>::Installed() || !Hooks::Detour<14608>::Installed())
        return {{"ok", false}, {"error", "form change observation unavailable"}};
    // In-flight callbacks finish in their original window. No clearing a table under its writers.
    s_window.store(std::make_shared<Window>());
    s_slot->store(&Record);
    return {{"ok", true}};
}

Json Read(bool aStop)
{
    if (aStop && s_slot)
        s_slot->store(nullptr);
    const auto window = aStop ? s_window.exchange(nullptr) : s_window.load();
    if (!window)
        return {{"ok", false}, {"error", "call change_log_reset first"}};
    const std::chrono::duration<double> elapsed = Clock::now() - window->start;
    auto buckets = Json::array();
    for (const auto& row : window->buckets)
    {
        const auto stored = row.key.load();
        if (!stored)
            continue;
        const auto recorded = row.recorded.load();
        const auto calls = recorded + row.declined.load();
        if (!calls)
            continue;
        const auto key = stored - 1;
        auto samples = Json::array();
        for (const auto& sample : row.samples)
            if (const auto id = sample.load())
                samples.push_back(id);
        buckets.push_back({{"type", key & 0xff}, {"flags", static_cast<uint32_t>(key >> 8)},
                           {"forced", (key >> 40) != 0}, {"calls", calls},
                           {"recorded", recorded}, {"samples", std::move(samples)}});
    }
    std::array<uint32_t, 256> distinct{};
    for (const auto& form : window->forms)
        if (const auto key = form.key.load())
            ++distinct[key >> 32];
    auto forms = Json::object();
    for (size_t i = 0; i < distinct.size(); ++i)
        if (distinct[i])
            forms[std::to_string(i)] = distinct[i];
    return {{"ok", true}, {"seconds", elapsed.count()}, {"buckets", std::move(buckets)}, {"forms", std::move(forms)},
            {"full", window->full.load()}, {"includes_removals", false}};
}

void Stop()
{
    if (s_slot)
        s_slot->store(nullptr);
    s_slot = nullptr;
    s_window.store(nullptr);
}
} // namespace ChangeCounts
} // namespace TestHarness
