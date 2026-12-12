#include <DefaultObjectManager.h>
#include <Forms/Script.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/World/GlobalForms.h>
#include <adapters/World/WorldRefs.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>

namespace Coop::Native
{
namespace
{
// VM writers and frame captures share only the installed character's ID set. Leaf lock:
// no engine calls, callbacks or progress notifications while held.
std::mutex s_counterLock;
std::set<uint32_t> s_counters;

TESGlobal* Global(TESForm* apForm)
{
    return apForm && apForm->formType == FormType::Global ? static_cast<TESGlobal*>(apForm) : nullptr;
}

const std::vector<uint32_t>& Defaults(const ModManager& aData)
{
    // The plugin table and its defaults stay fixed for this installation. Cache IDs, never form pointers.
    static const auto ids = [&] {
        const auto* wolf = DefaultObjectManager::GetObject(DefaultObjectManager::kWerewolfAvailablePerks);
        const auto* vampire = DefaultObjectManager::GetObject(DefaultObjectManager::kVampireAvailablePerks);
        std::vector<uint32_t> result;
        for (const auto* item : aData.globals)
        {
            if (!item || item->IsDeleted() || item->IsConstant() || item->IsTemporary() ||
                TimeData::IsCalendarGlobal(item->formID))
                continue;
            const auto* name = item->editorId.AsAscii();
            if (GlobalReading::CharacterCounter(name ? name : "", item == wolf || item == vampire))
                result.push_back(item->formID);
        }
        return result;
    }();
    return ids;
}

GlobalReading Read(const TESGlobal& aGlobal, bool aPersonal)
{
    return {aGlobal.formID, aGlobal.f, aGlobal.IsConstant(), TimeData::IsCalendarGlobal(aGlobal.formID), aPersonal};
}

bool Personal(uint32_t aForm)
{
    const auto* data = ModManager::Get();
    if (!data || !data->globals.length)
        return true;
    const auto& defaults = Defaults(*data);
    if (std::ranges::find(defaults, aForm) != defaults.end())
        return true;
    const std::lock_guard lock(s_counterLock);
    return s_counters.contains(aForm);
}

std::set<uint32_t> Snapshot(const ModManager& aData)
{
    const auto& defaults = Defaults(aData);
    const std::lock_guard lock(s_counterLock);
    s_counters.insert(defaults.begin(), defaults.end());
    return s_counters;
}
} // namespace

const TESGlobal* Assigned(Script* apScript, uint32_t aOpcode, uint32_t aOffset, bool aSkip, bool aScan, TargetIndex aIndex)
{
    if (!apScript || !apScript->data)
        return nullptr;
    const auto wanted = aIndex({apScript->data, apScript->dataSize}, aOpcode, aOffset, aSkip, aScan);
    if (!wanted || *wanted > apScript->referenceCount)
        return nullptr;
    uint32_t index{};
    for (const auto* ref : apScript->references)
        if (++index == *wanted)
            return ref ? Global(ref->form) : nullptr;
    return nullptr;
}

std::vector<GlobalReading> WorldRefs::Variables() const
{
    std::vector<GlobalReading> result;
    if (auto* data = ModManager::Get(); data && data->globals.length)
    {
        const auto counters = Snapshot(*data);
        for (const auto* item : data->globals)
            if (item && !item->IsDeleted())
                result.push_back(Read(*item, counters.contains(item->formID)));
    }
    return result;
}

std::optional<GlobalReading> WorldRefs::Variable(uint32_t aForm) const
{
    if (const auto* global = Global(TESForm::GetById(aForm)); global && !global->IsDeleted())
        return Read(*global, Personal(aForm));
    return {};
}

void WorldRefs::SetVariable(uint32_t aForm, float aValue)
{
    if (auto* global = Global(TESForm::GetById(aForm)); global && !global->IsDeleted() &&
        Read(*global, Personal(aForm)).Shared())
        global->f = aValue;
}

bool ObserveCounter(const TESGlobal& aGlobal, bool aPersonal, float aBefore)
{
    if (aGlobal.IsDeleted())
        return false;
    const auto write = Read(aGlobal, aPersonal);
    const std::lock_guard lock(s_counterLock);
    if (!write.Progress(s_counters.contains(write.form), aBefore))
        return false;
    s_counters.insert(write.form);
    return true;
}

void ForgetCounters()
{
    const std::lock_guard lock(s_counterLock);
    s_counters.clear();
}

void RememberCounters(const std::map<uint32_t, float>& aValues)
{
    const std::lock_guard lock(s_counterLock);
    for (const auto& [form, _] : aValues)
        s_counters.insert(form);
}

std::optional<std::map<uint32_t, float>> ReadCounters()
{
    const auto* data = ModManager::Get();
    if (!data || !data->globals.length)
        return {};
    std::map<uint32_t, float> values;
    for (const auto form : Snapshot(*data))
    {
        const auto* item = Global(TESForm::GetById(form));
        if (!item || item->IsDeleted() || !Read(*item, true).Mutable() || !std::isfinite(item->f))
            return {};
        values.emplace(form, item->f);
    }
    return values;
}

bool RestoreCounters(const std::map<uint32_t, float>& aValues)
{
    const auto* data = ModManager::Get();
    if (!data || !data->globals.length)
        return false;
    for (const auto form : Defaults(*data))
        if (!aValues.contains(form))
            return false;

    // Learned counters can be new to this game. Check every destination before the first write.
    std::vector<std::pair<TESGlobal*, float>> pending;
    std::set<uint32_t> ids;
    for (const auto& [id, value] : aValues)
    {
        auto* item = Global(TESForm::GetById(id));
        if (!item || item->IsDeleted() || !Read(*item, true).Mutable() || !std::isfinite(value))
            return false;
        pending.emplace_back(item, value);
        ids.insert(id);
    }
    {
        const std::lock_guard lock(s_counterLock);
        s_counters.swap(ids);
    }
    for (const auto& [item, value] : pending)
        item->f = value;
    return true;
}
} // namespace Coop::Native
