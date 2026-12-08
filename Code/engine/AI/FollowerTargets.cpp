#include <AI/FollowerTargets.h>

#include <AI/AIProcess.h>
#include <Actor.h>
#include <Forms/TESPackage.h>
#include <ActorExtension.h>
#include <Interface/UI.h>
#include <core/MainLoopTasks.h>
#include <Misc/ActorValueOwner.h>
#include <Papyrus/GuestScripts.h>
#include <PlayerCharacter.h>
#include <core/SessionIds.h>
#include <items/ContainerOpens.h>
#include <TESObjectREFR.h>
#include <atomic>
#include <utility>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/References.h>

namespace FollowerTargets
{
// 29846 resolves a PackageTarget (Forms/TESPackage.h) with this as its context.
struct Context
{
    TESObjectREFR* Actor;
    void* Quest;
};

namespace
{
static_assert(sizeof(Context) == 0x10);

struct Order
{
    uint32_t Reference;
    uint32_t Player;
    Followers::Command What;
};
using Targets = std::map<uint32_t, uint32_t>; // host reference -> member's reference handle
std::atomic<bool> s_active{};
std::atomic<std::shared_ptr<const Targets>> s_targets{std::make_shared<const Targets>()};
std::mutex s_lock;
std::vector<Order> s_orders;

void Record(const Actor* apActor, Followers::Command aWhat) noexcept
{
    const uint32_t cPlayer = GuestScripts::NativeGuest();
    if (!s_active || !cPlayer || !apActor)
        return;
    std::scoped_lock lock(s_lock);
    s_orders.push_back({apActor->formID, cPlayer, aWhat});
}

struct Teammate : Hooks::Detour<37717>
{
    static void Hook(Actor* apActor, bool aSet, bool aFavors)
    {
        Real(apActor, aSet, aFavors);
        Record(apActor, aSet ? Followers::Command::Recruit : Followers::Command::Dismiss);
    }
};

// 38465 receives the ActorValueOwner subobject (Actor +B8), as CommonLib's vfunc 04 does.
struct SetBase : Hooks::Detour<38465>
{
    static void Hook(ActorValueOwner* apOwner, uint32_t aValue, float aAmount)
    {
        Real(apOwner, aValue, aAmount);
        if (aValue == 95)
            Record(reinterpret_cast<Actor*>(reinterpret_cast<uint8_t*>(apOwner) - offsetof(Actor, actorValueOwner)),
                   aAmount == 0.f ? Followers::Command::Follow : Followers::Command::Wait);
    }
};

struct OpenInventoryMenu : Hooks::Detour<51140>
{
    static void Hook(TESObjectREFR* apRef, int32_t aMode)
    {
        // Players don't loot or pickpocket each other (TESNPC::Activate opens a corpse or a pickpocket here).
        if (auto* pActor = Cast<Actor>(apRef); pActor && ContainerOpens::Refused(pActor->GetExtension()->IsOtherPlayer()))
        {
            spdlog::info("ContainerOpens: {:X} is another player's character, not opened", apRef->formID);
            return;
        }
        if (s_active && apRef && aMode == 3 && s_targets.load()->contains(apRef->formID))
        {
            const uint32_t cPlayer = GuestScripts::NativeGuest();
            std::scoped_lock lock(s_lock);
            s_orders.push_back({apRef->formID, cPlayer ? cPlayer : 0x14, Followers::Command::Trade});
            return;
        }
        Real(apRef, aMode);
    }

    // Skyrim's own inventory menu, past this hook: a follower's opened for a guest (FollowerTargets::OpenInventory).
    static void Plain(TESObjectREFR* apRef, int32_t aMode)
    {
        Real(apRef, aMode);
    }
};

struct Resolve : Hooks::Detour<29846>
{
    static uint32_t* Hook(PackageTarget* apTarget, uint32_t* apOut, Context* apContext)
    {
        auto* pResult = Real(apTarget, apOut, apContext);
        if (!s_active || !apContext || !apContext->Actor || !apTarget || apTarget->targetType != 0)
            return pResult;
        const auto cTargets = s_targets.load();
        const auto it = cTargets->find(apContext->Actor->formID);
        if (it == cTargets->end())
            return pResult;
        const auto* pActor = static_cast<Actor*>(apContext->Actor); // only alias actors enter the target map
        const auto* pPackage = pActor->GetCurrentPackage();
        if (it->second && pPackage && pPackage->formID == 0x5C84B &&
            TESObjectREFR::GetByHandle(*apOut) == PlayerCharacter::Get())
            *apOut = it->second;
        return pResult;
    }
};

void Reevaluate(const Targets& acBefore, const Targets& acAfter) noexcept
{
    for (const auto& [cReference, cHandle] : acBefore)
        if (!acAfter.contains(cReference))
            if (auto* pActor = Cast<Actor>(TESForm::GetById(cReference)))
            {
                const auto* pPackage = pActor->GetCurrentPackage();
                pActor->EvaluatePackageNow(cHandle && pPackage && pPackage->formID == 0x5C84B && !pActor->IsInCombat());
            }
    for (const auto& [cReference, cHandle] : acAfter)
        if (!acBefore.contains(cReference) || acBefore.at(cReference) != cHandle)
            if (auto* pActor = Cast<Actor>(TESForm::GetById(cReference)))
            {
                spdlog::info("Followers: {:X} follows handle {:X}", cReference, cHandle);
                const auto* pPackage = pActor->GetCurrentPackage();
                pActor->EvaluatePackageNow(cHandle && pPackage && pPackage->formID == 0x5C84B && !pActor->IsInCombat());
            }
}

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<Teammate>();
    Hooks::Install<SetBase>();
    Hooks::Install<Resolve>();
    Hooks::Install<OpenInventoryMenu>();
});
} // namespace

bool OpenInventory(uint32_t aReference) noexcept
{
    auto* pActor = Cast<Actor>(TESForm::GetById(aReference));
    const auto* pUI = UI::Get();
    if (!pActor || !pUI || pUI->GetMenuOpen("ContainerMenu"))
        return false;
    OpenInventoryMenu::Plain(pActor, 3);
    return true;
}

void Start() noexcept
{
    s_active = true;
}
void Stop() noexcept
{
    s_active = false;
    Set({});
    std::scoped_lock lock(s_lock);
    s_orders.clear();
}

std::vector<Followers::Order> TakeOrders() noexcept
{
    std::vector<Order> orders;
    {
        std::scoped_lock lock(s_lock);
        orders = std::exchange(s_orders, {});
    }
    std::vector<Followers::Order> result;
    for (const auto& cOrder : orders)
        if (const auto cCharacter = Utils::GetSessionIdByFormId(cOrder.Player))
            result.push_back({cOrder.Reference, *cCharacter, cOrder.What});
    return result;
}

void Set(const std::vector<Followers::Target>& acTargets) noexcept
{
    const auto targets = std::make_shared<Targets>();
    for (const auto& cTarget : acTargets)
    {
        (*targets)[cTarget.Reference] = 0;
        if (const auto* pActor = Cast<Actor>(TESForm::GetById(Utils::GetFormIdBySessionId(cTarget.Character))))
            (*targets)[cTarget.Reference] = pActor->GetHandle().handle.iBits;
    }
    const auto cBefore = s_targets.load();
    if (*cBefore == *targets)
        return;
    s_targets = targets;
    MainLoopTasks::Queue([cBefore, targets] { Reevaluate(*cBefore, *targets); });
}
} // namespace FollowerTargets
