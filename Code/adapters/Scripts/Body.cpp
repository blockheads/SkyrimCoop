#include <Forms/TESQuest.h>
#include <Functions/Misc.h>
#include <Functions/Papyrus.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/Saves/Personal.h>
#include <adapters/Scripts/Body.h>
#include <adapters/Scripts/Dispatch.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <mutex>
#include <set>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
std::atomic<uint64_t> s_skipped{};
// Leaf lock. Publish a finished observation, never visit a script or log under this lock.
std::mutex s_rowsLock;
ScriptCapture s_capture;
ScriptSamples s_samples;
ScriptRestore s_restore;
NpcMethods s_methods;

void SkipState(const char* apOperation)
{
    if (s_skipped.fetch_add(1, std::memory_order_relaxed) == 0)
        spdlog::warn("Cannot {} personal script state. Continuing with the rest of the character. "
                     "Further skips are counted.", apOperation);
}

// ForEachBoundObject holds the VM's attached-scripts lock. Copy only names in Visit.
// FindBoundObject acquires that lock separately. Read slots and release pins outside both calls.
struct QuestScripts final : BSScript::IForEachScriptObjectFunctor
{
    explicit QuestScripts(uint32_t aQuest, bool aProbe = false) : probe(aProbe)
    {
        const auto* game = GameVM::Get();
        vm = game ? game->virtualMachine : nullptr;
        if (!vm)
            return;
        auto* policy = vm->GetObjectHandlePolicy();
        const auto* form = TESForm::GetById(aQuest);
        if (!policy || !form || form->formType != FormType::Quest || form->IsDeleted() || form->IsTemporary())
            return;
        handle = policy->GetHandleForObject(static_cast<uint32_t>(form->formType), form);
        if (handle && handle != policy->EmptyHandle())
            vm->ForEachBoundObject(handle, this);
    }

    uint32_t Visit(BSScript::Object* apObject, bool) override
    {
        bound = true;
        if (probe)
            return 0;
        const auto* type = apObject ? apObject->pType : nullptr;
        const auto* name = type && type->linkedValid >= 2 ? type->name.AsAscii() : nullptr;
        if (!name || !*name || names.size() == 32)
            complete = false;
        else
            names.emplace_back(name);
        return 1;
    }

    BSScript::IVirtualMachine* vm{};
    uint64_t handle{};
    bool complete{true}, bound{}, probe{};
    std::vector<std::string> names;
};

struct BoundScript
{
    BoundScript(const QuestScripts& aQuest, const std::string& aName)
    {
        if (aQuest.vm && aQuest.handle)
            aQuest.vm->FindBoundObject(aQuest.handle, aName.c_str(), &object);
    }
    NO_COPY_MOVE(BoundScript);
    ~BoundScript()
    {
        if (object)
            object->DecRef();
    }

    template <class F> void Variables(F aVisit) const
    {
        if (!object || !object->pType)
            return;
        auto* slot = reinterpret_cast<BSScript::Variable*>(object + 1);
        const auto walk = [&](const auto& self, const BSScript::ObjectTypeInfo* type) -> void {
            if (type->pParent)
                self(self, type->pParent);
            const auto* info = type->data ? type->GetVariables() : nullptr;
            for (uint32_t i = 0; i < type->variableCount; ++i, ++slot)
                if (info && info[i].name.AsAscii())
                    aVisit(type->name, info[i], *slot);
        };
        walk(walk, object->pType);
    }

    BSScript::Object* object{};
};

bool ReadTimers(uint64_t aHandle, PersonalQuest& aQuest, const PersonalChecks& aChecks)
{
    if constexpr (SkyrimRuntime::Version != std::array{1, 7, 104, 0})
        return false;
    auto* vm = GameVM::Get();
    if (!vm)
        return false;
    uint32_t real{}, game{};
    {
        const std::unique_lock lock(vm->clockLock, std::try_to_lock);
        if (!lock.owns_lock())
            return false;
        real = vm->milliseconds;
        game = vm->gameTicks;
    }
    Personal::UpdateTicks seconds, hours;
    {
        // Copy only the two entries for this quest. No allocations, engine calls or nested locks.
        const std::unique_lock lock(vm->updatesLock, std::try_to_lock);
        if (!lock.owns_lock())
            return false;
        const auto read = [aHandle](const VmUpdateHeap& heap, Personal::UpdateTicks& result) {
            if (heap.count > heap.capacity || heap.count > 65536 || (heap.count && !heap.entries))
                return false;
            for (uint32_t i = 0; i < heap.count; ++i)
                if (const auto* entry = heap.entries[i]; entry && entry->handle == aHandle)
                {
                    result = {entry->due, entry->interval, entry->once};
                    break;
                }
            return true;
        };
        if (!read(vm->realUpdates, seconds) || !read(vm->gameUpdates, hours))
            return false;
    }
    aQuest.real = aChecks.timer(seconds, real);
    aQuest.game = aChecks.timer(hours, game);
    return true;
}

void RestoreTimers(uint64_t aHandle, const PersonalQuest& aQuest)
{
    if constexpr (SkyrimRuntime::Version != std::array{1, 7, 104, 0})
        return;
    auto* vm = GameVM::Get();
    if (!vm || !aQuest.clocksKnown)
        return;
    // A replacement registration does not update the single flag. The engine owns the heaps.
    ENGINE_FUNCTION(stopReal, 53938);
    ENGINE_FUNCTION(stopGame, 53940);
    stopReal(vm, aHandle);
    stopGame(vm, aHandle);
    if (aQuest.real.ticks)
    {
        ENGINE_FUNCTION(startReal, 53937);
        startReal(vm, static_cast<float>(aQuest.real.ticks) / 1000.f, aHandle, aQuest.real.once);
    }
    if (aQuest.game.ticks)
    {
        ENGINE_FUNCTION(startGame, 53939);
        startGame(vm, static_cast<float>(aQuest.game.ticks) * (24.f / 1000.f), aHandle, aQuest.game.once);
    }
}

// Read only scalar locals and the original race. Quest, alias and effect bindings stay in the destination VM.
std::optional<ScriptField> Field(const std::string& aScript, const BSScript::ObjectTypeInfo::VariableInfo& aInfo,
                                 const BSScript::Variable& aValue, uintptr_t aRaceType)
{
    using Value = BSScript::Variable;
    if (aInfo.type == aValue.type)
    {
        if (aValue.type == Value::kBoolean)
            return ScriptField{aScript, NameKey(aInfo.name.AsAscii()), FieldKind::Boolean, aValue.data.b ? 1u : 0u};
        if (aValue.type == Value::kInteger)
            return ScriptField{aScript, NameKey(aInfo.name.AsAscii()), FieldKind::Integer,
                               std::bit_cast<uint32_t>(aValue.data.i)};
        if (aValue.type == Value::kFloat)
            return ScriptField{aScript, NameKey(aInfo.name.AsAscii()), FieldKind::Float,
                               std::bit_cast<uint32_t>(aValue.data.f)};
    }
    if (!aRaceType || aInfo.type != aRaceType || !ScriptDefinition::OriginalRace(aInfo.name.AsAscii()))
        return {};
    auto* race = aValue.GetObject();
    if (race && aValue.type != aRaceType)
        return {};
    const auto handle = race ? race->GetHandle() : 0;
    if (race && !BSScript::IsFormHandle(handle))
        return {};
    return ScriptField{aScript, NameKey(aInfo.name.AsAscii()), FieldKind::Race, BSScript::FormIdOfHandle(handle)};
}

bool Pack(BSScript::Variable& aSlot, FieldKind aKind, uint32_t aBits, BSScript::IVirtualMachine* apVm)
{
    switch (aKind)
    {
    case FieldKind::Boolean: aSlot.Set(aBits != 0); return true;
    case FieldKind::Integer: aSlot.Set(std::bit_cast<int32_t>(aBits)); return true;
    case FieldKind::Float:
    case FieldKind::ElapsedDays: aSlot.Set(std::bit_cast<float>(aBits)); return true;
    case FieldKind::Race:
        if (!aBits)
        {
            aSlot.Clear();
            return true;
        }
        if (auto* form = TESForm::GetById(aBits); form && form->formType == FormType::Race &&
            !form->IsDeleted() && !form->IsTemporary())
        {
            aSlot.SetForm(form, apVm);
            auto* packed = aSlot.GetObject();
            const auto handle = packed ? packed->GetHandle() : 0;
            return BSScript::IsFormHandle(handle) && BSScript::FormIdOfHandle(handle) == aBits;
        }
        return false;
    }
    return false;
}

struct Fields
{
    // References stay pinned while their variable slots are borrowed, including during a restore.
    std::vector<std::unique_ptr<BoundScript>> pins;
    std::vector<BSScript::Variable*> slots;
    PersonalQuest state;
    float day{};

    bool Read(const QuestScripts& aQuest, const PersonalChecks& aChecks)
    {
        const auto* clock = TimeData::Get();
        if (!aQuest.vm || !aQuest.complete || !clock || !clock->GameDaysPassed ||
            !std::isfinite(clock->GameDaysPassed->f))
            return false;
        day = clock->GameDaysPassed->f;
        BSScript::ObjectTypeInfo* race{};
        aQuest.vm->GetScriptObjectType2(static_cast<uint32_t>(FormType::Race), &race);
        bool complete = true;
        for (const auto& name : aQuest.names)
        {
            const auto& script = *pins.emplace_back(std::make_unique<BoundScript>(aQuest, name));
            if (!script.object || !script.object->pType || !script.object->pType->name.Is(name) ||
                (script.object->lockedBy & ~uintptr_t{1}))
            {
                complete = false;
                break;
            }
            const auto key = NameKey(name);
            script.Variables([&](const BSFixedString& type, const auto& info, BSScript::Variable& slot) {
                auto field = Field(key, info, slot, reinterpret_cast<uintptr_t>(race));
                if (!field)
                {
                    using Value = BSScript::Variable;
                    if (info.type == Value::kBoolean || info.type == Value::kInteger || info.type == Value::kFloat ||
                        (race && info.type == reinterpret_cast<uintptr_t>(race) && info.name.Is("::CureRace_var")))
                        complete = false;
                    return;
                }
                const auto* declaring = type.AsAscii();
                if (!declaring || slots.size() == kMaxScriptFields || !aChecks.store(*field, day, NameKey(declaring)))
                {
                    complete = false;
                    return;
                }
                slots.push_back(&slot);
                state.fields.push_back(std::move(*field));
            });
        }
        if (race)
            race->DecRef();
        return complete;
    }

    [[nodiscard]] bool Apply(const QuestScripts& aQuest, const PersonalQuest& aSaved, const PersonalChecks& aChecks) const
    {
        const auto values = aChecks.load(aSaved, state, day);
        if (!values)
            return false;
        // SetForm clears its destination even if binding fails. Pack into scratch before changing any live slot.
        std::vector<BSScript::Variable> packed(slots.size());
        for (size_t i = 0; i < slots.size(); ++i)
            if (!Pack(packed[i], state.fields[i].kind, (*values)[i], aQuest.vm))
                return false;
        for (const auto& pin : pins)
            if (pin->object->lockedBy & ~uintptr_t{1})
                return false;
        ENGINE_FUNCTION(assign, 104297);
        for (size_t i = 0; i < slots.size(); ++i)
            assign(slots[i], &packed[i]);
        RestoreTimers(aQuest.handle, aSaved);
        return true;
    }
};
} // namespace

void CountPersonalNpcCall(std::string_view aType, std::string_view aName)
{
    const std::lock_guard lock(s_rowsLock);
    s_methods.Count(aType, aName);
}

uint64_t SkippedBodyState()
{
    return s_skipped.load(std::memory_order_relaxed);
}

QuestStates ReadBodies(const PersonalChecks& aChecks, BodyRead aRead)
{
    using namespace std::chrono;
    const bool sample = aRead == BodyRead::FieldsOnly;
    const auto start = sample ? steady_clock::now() : steady_clock::time_point{};
    QuestStates result;
    ScriptCapture capture;
    std::set<uint32_t> seen;
    for (const auto id : aChecks.quests())
    {
        const bool full = result.size() == kMaxPersonalQuests;
        if (sample && full)
            break;
        if (!seen.insert(id).second)
            continue;
        ++capture.candidates;
        const QuestScripts quest(id, full);
        if (!quest.bound)
            continue;
        if (full)
        {
            ++capture.overflowQuests;
            ++capture.omittedQuests;
            SkipState("carry another quest in");
            continue;
        }
        Fields fields;
        if (fields.Read(quest, aChecks))
        {
            if (!sample)
            {
                fields.state.clocksKnown = ReadTimers(quest.handle, fields.state, aChecks);
                if (!fields.state.clocksKnown)
                    SkipState("read timers for");
            }
            if (aChecks.storeQuest(result, id, std::move(fields.state)))
            {
                ++capture.quests;
                capture.rows += static_cast<uint32_t>(fields.slots.size());
                continue;
            }
        }
        ++capture.omittedQuests;
        if (!sample)
            SkipState("capture");
    }
    if (sample)
    {
        const auto elapsed = duration_cast<microseconds>(steady_clock::now() - start);
        const std::lock_guard lock(s_rowsLock);
        s_samples.last = capture;
        ++s_samples.count;
        s_samples.lastMicros = static_cast<uint64_t>(elapsed.count());
        s_samples.totalMicros += s_samples.lastMicros;
        s_samples.peakMicros = std::max(s_samples.peakMicros, s_samples.lastMicros);
    }
    else
    {
        const std::lock_guard lock(s_rowsLock);
        s_capture = capture;
    }
    return result;
}

void RestoreBodies(const PersonalChecks& aChecks, const QuestStates& aStates)
{
    ScriptRestore restore;
    const auto owned = aStates.empty() ? std::vector<uint32_t>{} : aChecks.quests();
    for (const auto& [id, state] : aStates)
    {
        // A row in a save cannot make a story quest personal on this game.
        if (std::ranges::find(owned, id) != owned.end())
        {
            const QuestScripts quest(id);
            Fields fields;
            if (quest.bound && fields.Read(quest, aChecks))
            {
                if (fields.Apply(quest, state, aChecks))
                    continue;
                // Only two observed layouts can prove a missing or changed field.
                restore.unmatchedRows += aChecks.unmatched(state, fields.state);
            }
        }
        ++restore.unrestoredQuests;
        restore.unrestoredRows += static_cast<uint32_t>(state.fields.size());
        SkipState("restore");
    }
    const std::lock_guard lock(s_rowsLock);
    s_restore = restore;
}

namespace
{
uint32_t ForcedReference(TESQuest& aQuest)
{
    if constexpr (SkyrimRuntime::Version != std::array{1, 7, 104, 0})
        return 0;
    if (!aQuest.aliases.length || !aQuest.aliases.data)
        return 0;
    const auto* alias = aQuest.aliases[0];
    if (!alias || alias->fillType != 1 || aQuest.GetRefAlias(alias->aliasId) != alias)
        return 0;
    // 24013, ALFR. An empty ForceRefTo slot can have the same fill type. Read the definition, not the fill.
    struct ForcedAlias
    {
        BGSBaseAlias base;
        uint32_t handle;
    };
    static_assert(offsetof(ForcedAlias, handle) == 0x28);
    const auto handle = reinterpret_cast<const ForcedAlias*>(alias)->handle;
    return handle ? TESObjectREFR::FormIdByHandle(handle) : 0;
}
} // namespace

std::vector<uint32_t> Dispatch::PersonalQuests(bool (*aMatch)(ScriptQuest)) const
{
    std::vector<uint32_t> result;
    if (const auto* data = ModManager::Get())
        for (auto* quest : data->quests)
        {
            if (!quest || quest->IsDeleted() || quest->IsTemporary())
                continue;
            const auto* id = quest->idName.AsAscii();
            const ScriptDefinition definition{!quest->stages.Empty(), !quest->objectives.Empty(),
                                              quest->type != TESQuest::Type::None,
                                              (quest->flags & TESQuest::HasDialogueData) != 0,
                                              quest->scenes.length != 0, quest->startEvent, quest->aliases.length};
            const auto forced = definition.InspectAlias() ? ForcedReference(*quest) : 0;
            if (aMatch(definition.Record(id ? id : "", forced)))
                result.push_back(quest->formID);
        }
    return result;
}

bool ReferencesQuest(uint32_t aSource, uint32_t aTarget)
{
    const QuestScripts quest(aSource);
    if (!quest.vm || !quest.complete)
        return false;
    for (const auto& name : quest.names)
    {
        const BoundScript script(quest, name);
        bool found{};
        script.Variables([&](const auto&, const auto&, const BSScript::Variable& value) {
            if (auto* target = value.GetObject())
            {
                const auto handle = target->GetHandle();
                if (BSScript::IsFormHandle(handle) && BSScript::FormIdOfHandle(handle) == aTarget)
                    found = true;
            }
        });
        if (found)
            return true;
    }
    return false;
}

namespace
{
struct CallArguments final : BSScript::IFunctionArguments
{
    CallArguments(BSScript::IVirtualMachine& aVm, const BodyMethod& aMethod) : vm(aVm), method(aMethod) {}
    BSScript::IVirtualMachine& vm;
    const BodyMethod& method;

    bool Prepare(Statement* apArguments) const noexcept override
    {
        if (!apArguments || !apArguments->SetSize(static_cast<uint32_t>(method.arguments.size())) ||
            (!method.arguments.empty() && !apArguments->vars))
            return false;
        for (size_t i = 0; i < method.arguments.size(); ++i)
        {
            const auto& arg = method.arguments[i];
            auto& value = apArguments->vars[i];
            switch (arg.kind)
            {
            case ArgumentKind::Player:
                if (!PlayerCharacter::Get())
                    return false;
                value.SetActor(PlayerCharacter::Get(), &vm);
                if (!value.GetObject())
                    return false;
                break;
            case ArgumentKind::Boolean: value.Set(arg.bits != 0); break;
            case ArgumentKind::Integer: value.Set(std::bit_cast<int32_t>(arg.bits)); break;
            case ArgumentKind::Float: value.Set(std::bit_cast<float>(arg.bits)); break;
            default: return false;
            }
        }
        return true;
    }
};

bool Matches(BSScript::IFunction& aFunction, const BodyMethod& aMethod)
{
    using Value = BSScript::Variable;
    if (aFunction.GetIsNative() || aFunction.GetIsStatic() || aFunction.GetIsEmpty() ||
        aFunction.GetFunctionType() != BSScript::FunctionType::kNormal ||
        aFunction.GetReturnType().type != Value::kEmpty || aFunction.GetParamCount() != aMethod.arguments.size() ||
        !aFunction.GetObjectTypeName().Is(aMethod.script) || !aFunction.GetName().Is(aMethod.name))
        return false;
    for (uint32_t i = 0; i < aMethod.arguments.size(); ++i)
    {
        BSFixedString name;
        Value::Type type{};
        aFunction.GetParam(i, name, type);
        switch (aMethod.arguments[i].kind)
        {
        case ArgumentKind::Player:
            if (type <= Value::kMax || (type & 1) != 0 ||
                !reinterpret_cast<const BSScript::ObjectTypeInfo*>(type)->name.Is("Actor"))
                return false;
            break;
        case ArgumentKind::Boolean: if (type != Value::kBoolean) return false; break;
        case ArgumentKind::Integer: if (type != Value::kInteger) return false; break;
        case ArgumentKind::Float: if (type != Value::kFloat) return false; break;
        default: return false;
        }
    }
    return true;
}
} // namespace

ScriptStatus Dispatch::PersonalStatus() const
{
    const auto input = m_input();
    const auto calls = input ? input->scripts.load() : nullptr;
    auto status = calls ? calls->PersonalStatus() : ScriptStatus{};
    status.skippedState = SkippedBodyState();
    const std::lock_guard lock(s_rowsLock);
    status.capture = s_capture;
    status.samples = s_samples;
    status.restore = s_restore;
    status.npcMethods = s_methods;
    return status;
}

void Dispatch::WarnScript(BodyDrop aReason)
{
    spdlog::warn("Dropped a personal script operation ({}). Further drops are counted.",
                 kBodyDropNames[static_cast<size_t>(aReason)]);
}

bool Dispatch::Invoke(const BodyMethod& aMethod)
{
    const auto calls = Active();
    if (!calls || !calls->Records().GuestMethod(*calls->View(), aMethod.quest))
        return false;
    const QuestScripts quest(aMethod.quest);
    if (!quest.vm || !quest.complete)
        return false;
    for (const auto& name : quest.names)
    {
        if (!SameName(name, aMethod.script))
            continue;
        const BoundScript script(quest, name);
        auto* type = script.object ? script.object->pType : nullptr;
        if (!type || !type->name.Is(name) || type->namedStateCount)
            return false;
        // Only a method the bound script itself declares. Never resolve an inherited native, event or
        // state override by a name from the packet. Dispatch using the installed function's own names.
        for (auto* member : type->GetMemberFunctions())
            if (member && Matches(*member, aMethod) && Active() == calls)
            {
                CallArguments args(*quest.vm, aMethod);
                void* callback{};
                return quest.vm->DispatchMethodCall(quest.handle, type->name, member->GetName(), &args, &callback);
            }
    }
    return false;
}
} // namespace Coop::Native
