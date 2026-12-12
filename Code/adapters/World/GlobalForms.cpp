#include <DefaultObjectManager.h>
#include <Forms/Script.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/World/GlobalForms.h>
#include <adapters/World/WorldRefs.h>
#include <algorithm>
#include <cmath>

namespace Coop::Native
{
namespace
{
TESGlobal* Global(TESForm* apForm)
{
    return apForm && apForm->formType == FormType::Global ? static_cast<TESGlobal*>(apForm) : nullptr;
}

const std::vector<uint32_t>& Counters(const ModManager& aData)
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

GlobalReading Read(const TESGlobal& aGlobal)
{
    const auto* data = ModManager::Get();
    return {aGlobal.formID, aGlobal.f, aGlobal.IsConstant(), TimeData::IsCalendarGlobal(aGlobal.formID),
            !data || std::ranges::find(Counters(*data), aGlobal.formID) != Counters(*data).end()};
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
    if (auto* data = ModManager::Get())
        for (const auto* item : data->globals)
            if (item && !item->IsDeleted())
                result.push_back(Read(*item));
    return result;
}

std::optional<GlobalReading> WorldRefs::Variable(uint32_t aForm) const
{
    if (const auto* global = Global(TESForm::GetById(aForm)); global && !global->IsDeleted())
        return Read(*global);
    return {};
}

void WorldRefs::SetVariable(uint32_t aForm, float aValue)
{
    if (auto* global = Global(TESForm::GetById(aForm)); global && !global->IsDeleted() && Read(*global).Shared())
        global->f = aValue;
}

std::optional<std::map<uint32_t, float>> ReadCounters()
{
    const auto* data = ModManager::Get();
    if (!data || !data->globals.length)
        return {};
    std::map<uint32_t, float> values;
    for (const auto form : Counters(*data))
    {
        const auto* item = Global(TESForm::GetById(form));
        if (!item || item->IsDeleted() || !std::isfinite(item->f))
            return {};
        values.emplace(form, item->f);
    }
    return values;
}

bool RestoreCounters(const std::map<uint32_t, float>& aValues)
{
    // Validate the entire set against this installation. A sheet cannot name an arbitrary quest counter.
    const auto* data = ModManager::Get();
    if (!data || !data->globals.length || aValues.size() != Counters(*data).size())
        return false;
    std::vector<std::pair<TESGlobal*, float>> pending;
    for (const auto& [id, value] : aValues)
    {
        auto* item = Global(TESForm::GetById(id));
        if (!item || item->IsDeleted() || item->IsTemporary() || item->IsConstant() ||
            TimeData::IsCalendarGlobal(id) || !Read(*item).personal || !std::isfinite(value))
            return false;
        pending.emplace_back(item, value);
    }
    for (const auto& [item, value] : pending)
        item->f = value;
    return true;
}
} // namespace Coop::Native
