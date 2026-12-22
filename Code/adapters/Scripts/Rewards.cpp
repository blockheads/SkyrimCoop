#include <Forms/BGSPerk.h>
#include <Forms/TESForm.h>
#include <Functions/Forms.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Saves/Knowledge.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Rewards.h>
#include <algorithm>
#include <intrin.h>
#include <party/RewardTypes.h>
#include <spdlog/spdlog.h>
#include <string_view>
#include <utility>

namespace Coop::Native
{
namespace
{
bool Matches(Award aKind, TESForm* apForm)
{
    if (!apForm || apForm->IsDeleted())
        return false;
    using enum Award;
    switch (aKind)
    {
    case AddPerk:
    case RemovePerk:
        return Cast<BGSPerk>(apForm) != nullptr;
    case TeachWord:
    case UnlockWord:
        return apForm->formType == FormType::WordOfPower;
    case AddSpell:
    case RemoveSpell:
        return apForm->formType == FormType::Spell;
    case AddShout:
    case RemoveShout:
        return apForm->formType == FormType::Shout;
    case SetFactionRank:
    case AddToFaction:
    case RemoveFromFaction:
        return apForm->formType == FormType::Faction;
    default:
        return false;
    }
}

struct Arguments final : BSScript::IFunctionArguments
{
    Arguments(BSScript::IVirtualMachine* apVm, const StoryReward& aReward, TESForm* apForm, bool aQuiet)
        : vm(apVm), reward(aReward), form(apForm), quiet(aQuiet)
    {
    }

    bool Prepare(Statement* apArguments) const noexcept override
    {
        using enum Award;
        const auto kind = reward.kind;
        const bool value = kind == AdvanceSkill || kind == ModActorValue || kind == ForceActorValue;
        const bool count = kind == IncrementSkillBy || kind == SetFactionRank;
        if (!apArguments->SetSize(value || count || kind == AddSpell ? 2U : 1U))
            return false;
        auto* args = apArguments->vars;
        if (form)
        {
            args[0].SetForm(form, vm);
            if (!args[0].GetObject())
                return false;
        }
        else if (kind == AddPerkPoints)
            args[0].Set(reward.count);
        else
            args[0].Set(reward.name.c_str());

        if (value)
            args[1].Set(reward.amount);
        else if (count)
            args[1].Set(reward.count);
        else if (kind == AddSpell)
            args[1].Set(reward.verbose && !quiet);
        return true;
    }

    BSScript::IVirtualMachine* vm;
    const StoryReward& reward;
    TESForm* form;
    bool quiet;
};

struct StatArguments final : BSScript::IFunctionArguments
{
    explicit StatArguments(const PlayerStat& aCall) : call(aCall)
    {
    }
    bool Prepare(Statement* apArguments) const noexcept override
    {
        if (!apArguments->SetSize(call.kind == StatKind::Increment ? 2U : 1U))
            return false;
        if (call.kind == StatKind::Achievement)
            apArguments->vars[0].Set(call.amount);
        else
            apArguments->vars[0].Set(call.name.c_str());
        if (call.kind == StatKind::Increment)
            apArguments->vars[1].Set(call.amount);
        return true;
    }
    const PlayerStat& call;
};

struct StatReturned final : BSScript::IStackCallbackFunctor
{
    explicit StatReturned(std::shared_ptr<StatCompletion> aResult) : result(std::move(aResult))
    {
    }
    void operator()(BSScript::Variable aValue) override
    {
        if (aValue.type == BSScript::Variable::kInteger)
            result->value = aValue.data.i;
        result->done.store(true);
    }
    std::shared_ptr<StatCompletion> result;
};

struct Returned final : BSScript::IStackCallbackFunctor
{
    explicit Returned(std::shared_ptr<std::atomic_bool> aDone) : done(std::move(aDone))
    {
    }
    void operator()(BSScript::Variable) override
    {
        done->store(true);
    }
    std::shared_ptr<std::atomic_bool> done;
};

bool Queue(BSScript::IVirtualMachine& aVm, uint64_t aHandle, const BSFixedString& aType, const BSFixedString& aMethod,
           BSScript::IFunctionArguments& aArgs, BSScript::IStackCallbackFunctor* apCallback)
{
    apCallback->refCount = 1;
    void* raw = apCallback;
    const bool queued = aHandle ? aVm.DispatchMethodCall(aHandle, aType, aMethod, &aArgs, &raw)
                                : aVm.DispatchStaticCall(aType, aMethod, &aArgs, &raw);
    // Dispatch receives a BSTSmartPointer by reference. Drop only the reference it left us.
    auto* remaining = static_cast<BSScript::IStackCallbackFunctor*>(raw);
    if (remaining && _InterlockedDecrement(reinterpret_cast<volatile long*>(&remaining->refCount)) == 0)
        delete remaining;
    return queued;
}
} // namespace

void Dispatch::Warn(RewardProblem aProblem, uint64_t aThrough, const StoryReward& aReward)
{
    const char* reason{};
    switch (aProblem)
    {
    case RewardProblem::Refused:
        reason = "native refused";
        break;
    case RewardProblem::NoCompletion:
        reason = "VM timed out";
        break;
    case RewardProblem::StillPresent:
        reason = "revocation still pending";
        break;
    case RewardProblem::Unreadable:
        reason = "waiting for character checkpoint";
        break;
    case RewardProblem::HostUnreadable:
        reason = "host sheet unavailable, retaining previous record";
        break;
    }
    spdlog::warn("Reward warning #{} at {} (kind {}, form {:08X}, value {}): {}", ++m_rewardWarnings, aThrough,
                 static_cast<unsigned>(aReward.kind), aReward.form, aReward.name, reason);
}

bool QueueReward(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aDone)
{
    const auto call = std::ranges::find(kRewardNatives, aReward.kind, &RewardNative::kind);
    const auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    auto* player = PlayerCharacter::Get();
    if (!vm || !player)
        return false;
    auto* form = aReward.form ? TESForm::GetById(aReward.form) : nullptr;
    if (aReward.kind == Award::Relationship)
    {
        if (!form || form->formType != FormType::Npc || form->IsDeleted() || !player->baseForm)
            return false;
        // 24075 takes the two bases, so an unloaded spouse needs no actor or copy. BGSRelationship stores a Papyrus rank
        // (4 lover to -4 archnemesis) as a level, 0 lover to 8 (24074).
        ENGINE_FUNCTION(setRank, 24075);
        setRank(player->baseForm, form, 4 - aReward.count);
        aDone->store(true);
        return true;
    }
    if (call == kRewardNatives.end() || (aReward.form && !Matches(aReward.kind, form)))
        return false;

    // A late join loaded the host's learned words from the ESS. Do not show an old wall again.
    if (aQuiet && aReward.kind == Award::TeachWord && form && (form->formFlags & kPlayerKnows))
    {
        aDone->store(true);
        return true;
    }

    BSScript::Variable self;
    uint64_t handle{};
    if (std::string_view(call->type) == "Actor")
    {
        self.SetActor(player, vm);
        if (!self.GetObject())
            return false;
        handle = self.GetObject()->GetHandle();
        if (!handle || !vm->GetObjectHandlePolicy() || handle == vm->GetObjectHandlePolicy()->EmptyHandle())
            return false;
    }
    Arguments args(vm, aReward, form, aQuiet);
    const BSFixedString type(call->type);
    const BSFixedString method(call->function);
    return Queue(*vm, handle, type, method, args, new Returned(std::move(aDone)));
}

bool QueueStat(BSScript::IVirtualMachine& aVm, const BSFixedString& aMethod, const PlayerStat& aCall,
               std::shared_ptr<StatCompletion> aResult)
{
    StatArguments args(aCall);
    return Queue(aVm, 0, BSFixedString("Game"), aMethod, args, new StatReturned(std::move(aResult)));
}
} // namespace Coop::Native
