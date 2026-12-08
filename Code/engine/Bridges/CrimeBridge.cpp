#include <Bridges/CrimeBridge.h>

#include <Actor.h>
#include <Crime.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraOwnership.h>
#include <core/FormIds.h>
#include <core/ItemIds.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <AI/AIProcess.h>
#include <ActorExtension.h>
#include <Memory.h>
#include <TES.h>
#include <Utils.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Papyrus/GuestScripts.h>
#include <PlayerCharacter.h>
#include <crime/CrimeRules.h>
#include <core/SessionIds.h>

#include <atomic>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <Functions/Misc.h>
#include <Functions/References.h>
#include <ScopedSet.h>
#include <ItemCalls.h>

namespace
{
std::atomic<ICrimeBridge::Role> s_role{};
std::mutex s_mutex;
std::vector<CrimeRequest> s_actions;
std::vector<CrimeConfiscation> s_confiscations;
std::vector<CrimeReport> s_reports;
std::vector<uint32_t> s_finedFighters; // PayFine: the paid hold's NPCs that fought a party body
std::vector<CrimeItem> s_containerItems;
thread_local Actor* t_criminal{};
thread_local Actor* t_payer{};
thread_local Actor* t_warned{}; // the guest's copy a running steal warning's step names (procedure 40)
uint32_t s_lockAttempt{};
std::atomic<uint32_t> s_caughtLock{};
bool s_reactionHooksAttempted{};

bool OtherPlayer(Actor* aActor) noexcept
{
    return aActor && aActor->GetExtension()->IsOtherPlayer();
}

bool PlayerEnemy(const TESFaction* aFaction) noexcept
{
    // TESFaction flags +0x58, kPlayerIsEnemy (24504/24505, AE 1.6.1170).
    return aFaction && (reinterpret_cast<const CrimeEngine::Faction*>(aFaction)->Flags & 8);
}

std::span<TESFaction* const> CrimeFactions() noexcept
{
    const auto* data = ModManager::Get();
    if (!data)
        return {};
    // TESDataHandler's form arrays: +0x10 + form type (FACT=11) * 0x18.
    const auto& factions = reinterpret_cast<const CrimeEngine::DataHandler*>(data)->Factions;
    return {factions.data, factions.length};
}

using NativeGold = CrimeEngine::Gold;

CrimeEngine::GoldMap& Gold(PlayerCharacter* aPlayer) noexcept
{
    return reinterpret_cast<CrimeEngine::Player*>(aPlayer)->Bounty;
}

NativeGold* FindGold(PlayerCharacter* aPlayer, const TESFaction* aFaction) noexcept
{
    const auto& map = Gold(aPlayer);
    if (!map.Entries)
        return nullptr;
    for (uint32_t i = 0; i < map.Capacity; ++i)
        if (map.Entries[i].Next && map.Entries[i].Faction == aFaction)
            return &map.Entries[i].Value;
    return nullptr;
}

void Target(CrimeRequest& aRequest, const TESObjectREFR* aRef) noexcept
{
    if (!aRef)
        return;
    if (const auto cSessionId = Utils::GetSessionIdByFormId(aRef->formID))
        aRequest.TargetActor = *cSessionId;
    else if (const auto cGameId = ToSession(aRef->formID))
        aRequest.Target = *cGameId;
}

void Queue(CrimeRequest aRequest) noexcept
{
    std::lock_guard lock(s_mutex);
    s_actions.push_back(std::move(aRequest));
}

void QueueItemCrime(CrimeAction aAction, TESObjectREFR* aTarget, const TESForm* aItem, int32_t aCount,
                   bool aWarning = false, const TESForm* aOwner = nullptr)
{
    if (!aItem || aCount <= 0)
        return;
    if (auto item = ToSession(aItem->formID))
    {
        CrimeRequest request;
        request.Action = aAction;
        Target(request, aTarget);
        request.Item = *item;
        request.Owner = aOwner ? ToSession(aOwner->formID).value_or(GameId{}) : GameId{};
        request.Count = static_cast<uint32_t>(aCount);
        request.AllowWarning = aWarning;
        Queue(std::move(request));
    }
}

struct ReportCrime : Hooks::Detour<37679>
{
    static void Hook(Actor* aReporter, CrimeEngine::Crime* aCrime)
    {
        Real(aReporter, aCrime);
        // 37679 shows "<bounty> sAddCrimeGold <faction>" only here when the party's player is the criminal.
        if (s_role != ICrimeBridge::Role::Host || !aCrime || !aCrime->Faction || !(aCrime->Bounty & 0xFFFF) ||
            TESObjectREFR::GetByHandle(aCrime->Criminal) != PlayerCharacter::Get())
            return;
        if (auto faction = ToSession(reinterpret_cast<TESForm*>(aCrime->Faction)->formID))
        {
            std::lock_guard lock(s_mutex);
            s_reports.push_back({*faction, aCrime->Bounty & 0xFFFF});
        }
    }
};

struct ContainerTake : Hooks::Detour<51141>
{
    static bool Hook(void* aMenu, ExtraContainerChanges::Entry* aEntry, uint32_t aCount, bool aTaking)
    {
        static const VersionDbPtr<uint32_t> mode(405937);
        if (s_role != ICrimeBridge::Role::Guest || *mode.Get() != 1 || !aEntry || !aEntry->form)
            return Real(aMenu, aEntry, aCount, aTaking);
        CrimeItem line;
        const auto* value = &static_cast<CrimeEngine::ContainerMenu*>(aMenu)->StealValue;
        const auto before = *value;
        line.Item.BaseId = ItemId(aEntry->form->formID).value_or(GameId{});
        line.Taking = aTaking;
        if (aEntry->dataList)
            for (auto* extra : *aEntry->dataList)
                if (extra)
                {
                    if (line.Owners.empty())
                        ItemCalls::GetItemFromExtraData(line.Item, extra);
                    const auto* ownership = static_cast<ExtraOwnership*>(extra->GetByType(ExtraDataType::Ownership));
                    const auto* count = static_cast<ExtraCount*>(extra->GetByType(ExtraDataType::Count));
                    line.Owners.push_back({ownership && ownership->owner
                                               ? ToSession(ownership->owner->formID).value_or(GameId{})
                                               : GameId{},
                                           count ? static_cast<uint32_t>(count->count) : 1u});
                }
        line.Item.Count = static_cast<int32_t>(aCount);
        const bool result = Real(aMenu, aEntry, aCount, aTaking);
        std::lock_guard lock(s_mutex);
        if (!before)
            s_containerItems.clear();
        if (*value > before && line.Item.BaseId && line.Item.Count > 0)
            s_containerItems.push_back(std::move(line));
        return result;
    }
};

struct LockOpen : Hooks::Detour<51959>
{
    static uintptr_t Hook(TESObjectREFR* aRef)
    {
        if (!++s_lockAttempt)
            ++s_lockAttempt;
        return Real(aRef);
    }
};

struct LockCrime : Hooks::Detour<51981>
{
    static bool Hook(void* aMenu)
    {
        if (s_role != ICrimeBridge::Role::Guest)
            return Real(aMenu);
        if (s_lockAttempt && s_caughtLock == s_lockAttempt)
        {
            static_cast<CrimeEngine::LockpickMenu*>(aMenu)->Reported = true;
            return true;
        }
        static const VersionDbPtr<TESObjectREFR*> target(406271);
        if (auto* ref = *target.Get())
        {
            CrimeRequest request;
            request.Action = CrimeAction::Lockpick;
            Target(request, ref);
            request.Count = s_lockAttempt;
            Queue(std::move(request));
        }
        return false; // Host witnesses judge every attempt; no local crime is created.
    }

    // Skyrim's own lockpick crime, past this hook: the host judging a guest's attempt (CrimeBridge::Judge).
    static bool Plain(void* aMenu)
    {
        return Real(aMenu);
    }
};

struct Steal : Hooks::Detour<37422>
{
    static void Hook(Actor* aActor, TESObjectREFR* aRef, TESForm* aItem, int32_t aCount, int32_t aTotal, TESForm* aOwner,
               bool aWarning)
    {
        if (s_role == ICrimeBridge::Role::Guest && aActor == PlayerCharacter::Get())
        {
            if (!aItem && aTotal > 0)
            {
                CrimeRequest request;
                request.Action = CrimeAction::ContainerTheft;
                Target(request, aRef);
                request.AllowWarning = aWarning;
                {
                    std::lock_guard lock(s_mutex);
                    request.Items = std::exchange(s_containerItems, {});
                }
                if (!request.Items.empty())
                    Queue(std::move(request));
                return;
            }
            QueueItemCrime(CrimeAction::Theft, aRef, aItem, aCount, aWarning, aOwner);
            return;
        }
        // Activation replay on a guest copy is not a second theft: the guest sends its native alarm.
        if (s_role == ICrimeBridge::Role::Host && OtherPlayer(aActor))
            return;
        Real(aActor, aRef, aItem, aCount, aTotal, aOwner, aWarning);
    }

    // Skyrim's own alarm, past this hook: the host raising a guest's theft (CrimeBridge::Judge).
    static void Plain(Actor* aActor, TESObjectREFR* aRef, TESForm* aItem, int32_t aCount, int32_t aTotal, TESForm* aOwner,
               bool aWarning)
    {
        Real(aActor, aRef, aItem, aCount, aTotal, aOwner, aWarning);
    }
};

struct Pickpocket : Hooks::Detour<37423>
{
    static void Hook(PlayerCharacter* aPlayer, TESObjectREFR* aVictim, TESForm* aItem, int32_t aCount)
    {
        // AttemptPickpocket (40654) raises the player's caught alarm with no item and count 0: the host's raises it.
        if (s_role == ICrimeBridge::Role::Guest && aPlayer == PlayerCharacter::Get())
        {
            CrimeRequest request;
            request.Action = CrimeAction::Pickpocket;
            Target(request, aVictim);
            Queue(std::move(request));
            return;
        }
        Real(aPlayer, aVictim, aItem, aCount);
    }

    // Skyrim's own alarm, past this hook: the host raising a guest's caught pickpocket (CrimeBridge::Judge).
    static void Plain(PlayerCharacter* aPlayer, TESObjectREFR* aVictim, TESForm* aItem, int32_t aCount)
    {
        Real(aPlayer, aVictim, aItem, aCount);
    }
};

struct Assault : Hooks::Detour<37425>
{
    static void Hook(Actor* aVictim, Actor* aAttacker, bool aHostile, uint32_t aValue)
    {
        if (s_role == ICrimeBridge::Role::Guest)
            return; // The host's damage replay already raises this alarm.
        const ScopedSet scope(t_criminal, s_role == ICrimeBridge::Role::Host && OtherPlayer(aAttacker) ? aAttacker : t_criminal);
        Real(aVictim, t_criminal ? PlayerCharacter::Get() : aAttacker, aHostile, aValue);
    }
};

struct Murder : Hooks::Detour<37426>
{
    static void Hook(Actor* aVictim, Actor* aAttacker)
    {
        if (s_role == ICrimeBridge::Role::Guest)
            return;
        const ScopedSet scope(t_criminal, s_role == ICrimeBridge::Role::Host && OtherPlayer(aAttacker) ? aAttacker : t_criminal);
        Real(aVictim, t_criminal ? PlayerCharacter::Get() : aAttacker);
    }
};

struct Werewolf : Hooks::Detour<37428>
{
    static void Hook(Actor* aWitness, Actor* aActor)
    {
        if (s_role == ICrimeBridge::Role::Guest)
            return;
        const ScopedSet scope(t_criminal, s_role == ICrimeBridge::Role::Host && OtherPlayer(aActor) ? aActor : t_criminal);
        Real(aWitness, t_criminal ? PlayerCharacter::Get() : aActor);
    }
};

struct Trespass : Hooks::Detour<37427>
{
    static void Hook(Actor* aActor, TESObjectREFR* aRef, TESForm* aOwner, uint32_t aCrime)
    {
        if (s_role == ICrimeBridge::Role::Guest)
            return;
        const ScopedSet scope(t_criminal, s_role == ICrimeBridge::Role::Host && OtherPlayer(aActor) ? aActor : t_criminal);
        Real(t_criminal ? PlayerCharacter::Get() : aActor, aRef, aOwner, aCrime);
    }
};

struct ProcessKnowledge : Hooks::Detour<39515>
{
    static void* Hook(void* aProcess, Actor* aWitness, Actor* aTarget)
    {
        // RequestDetectionLevel (37764), GetDetectionState (37758, used by HighestDetection)
        // and murder all read here. One scoped target adjustment covers all three paths.
        return Real(aProcess, aWitness,
                                    t_criminal && aTarget == PlayerCharacter::Get() ? t_criminal : aTarget);
    }
};

std::mutex s_pendingMutex; // 39631 runs on the AI threads
CrimeRules::PendingCriminals s_pending; // by the witness's process

struct SetPendingCrime : Hooks::Detour<39557>
{
    static void* Hook(AIProcess* aProcess, void* aCrime)
    {
        // Every alarm gives its witnesses the crime (39557); in Judge's scope it is a guest's copy's.
        {
            std::lock_guard lock(s_pendingMutex);
            s_pending.Set(reinterpret_cast<uintptr_t>(aProcess), reinterpret_cast<uintptr_t>(aCrime),
                          t_criminal ? t_criminal->formID : 0);
        }
        return Real(aProcess, aCrime);
    }

    // Skyrim's own set, past this hook: no pending criminal recorded (ProcessPendingCrime's unseen path).
    static void* Plain(AIProcess* aProcess, void* aCrime)
    {
        return Real(aProcess, aCrime);
    }
};

struct ProcessPendingCrime : Hooks::Detour<39631>
{
    static void* Hook(AIProcess* aProcess, Actor* aWitness)
    {
        // The witness's look at the crime's criminal (39631) is at the guest's copy, not the host's player.
        const auto cKey = reinterpret_cast<uintptr_t>(aProcess);
        const auto* high = aProcess ? aProcess->highProcess : nullptr;
        const auto cCrime = [high] { return high ? reinterpret_cast<uintptr_t>(high->pendingCrime) : uintptr_t{}; };
        uint32_t copyId{};
        {
            std::lock_guard lock(s_pendingMutex);
            copyId = s_pending.Of(cKey, cCrime());
        }
        if (!copyId)
            return Real(aProcess, aWitness);
        auto* copy = Cast<Actor>(TESForm::GetById(copyId));
        void* result{};
        if (OtherPlayer(copy))
        {
            const ScopedSet scope(t_criminal, copy);
            result = Real(aProcess, aWitness);
        }
        else if (auto* crime = reinterpret_cast<CrimeEngine::Crime*>(cCrime()))
        {
            // The thief left: nobody sees it. 39631's unseen path, as Crime__RemoveWitness (42507) and the drop.
            ENGINE_FUNCTION(removeWitness, 42507);
            const uint32_t cHandle = aWitness ? aWitness->GetHandle().handle.iBits : 0;
            if (cHandle)
                removeWitness(crime, &cHandle);
            result = ::SetPendingCrime::Plain(aProcess, nullptr);
        }
        std::lock_guard lock(s_pendingMutex);
        s_pending.Judged(cKey, cCrime());
        return result;
    }
};

struct FindKnowledgeState : Hooks::Detour<37757>
{
    static void* Hook(Actor* aWitness, Actor* aTarget)
    {
        // 37757 reads the knowledge without 39515 (39514 -> 39763); 39631's unseen drop asks it of the criminal.
        return Real(aWitness, t_criminal && aTarget == PlayerCharacter::Get() ? t_criminal : aTarget);
    }
};

struct GetCrimeGold : Hooks::Detour<37379>
{
    static uint32_t Hook(Actor* aActor, TESFaction* aFaction)
    {
        // NPC bodies normally read the faction's NPC-base map, where a guest has no bounty.
        // Every player's actor exposes the same native player bounty, without writing fake NPC crimes.
        if (s_role != ICrimeBridge::Role::Offline && OtherPlayer(aActor) && PlayerCharacter::Get())
        {
            ENGINE_FUNCTION(get, 40641);
            return get(PlayerCharacter::Get(), aFaction);
        }
        return Real(aActor, aFaction);
    }
};

struct KnownCrime : Hooks::Detour<41354>
{
    static bool Hook(ProcessLists* aProcesses, TESObjectREFR* aVictim, TESObjectREFR* aCriminal, Actor* aWitness,
                    uint32_t aType, int32_t aUnknown, int32_t aDay)
    {
        // The native record is the party's. Conditions such as GetCrime/GetCrimeKnown
        // querying a guest must find that same record, with the original victim/witness filters.
        if (s_role == ICrimeBridge::Role::Host && OtherPlayer(Cast<Actor>(aCriminal)))
            aCriminal = PlayerCharacter::Get();
        return Real(aProcesses, aVictim, aCriminal, aWitness, aType, aUnknown, aDay);
    }
};

bool CriminalInterest(Actor* aWitness)
{
    if (!aWitness || OtherPlayer(aWitness))
        return false;
    ENGINE_FUNCTION(crimes, 11726);
    const auto* known = crimes(&aWitness->extraData);
    CrimeRules::Grudge grudge{.FactionEnemy = PlayerEnemy(aWitness->GetCrimeFaction()),
                              .Victim = known && (known->entry.data || known->entry.next),
                              .AngryWithPlayer = aWitness->IsAngryWithPlayer()};
    if (CrimeRules::PartyIsCriminalTo(grudge))
        return true;
    // KnownCrime (41354): any victim, any day; only the player's (the party's) crimes are kept (41349).
    auto* player = PlayerCharacter::Get();
    for (uint32_t type = 0; player && type < CrimeEngine::cCrimeTypes && !grudge.Witness; ++type)
        grudge.Witness = ProcessLists::Get()->HasKnownCrime(nullptr, player, aWitness, type, 0, -1);
    return CrimeRules::PartyIsCriminalTo(grudge);
}

Hooks::TrampolineOf<37534> RealCrimeAttack;
bool HookCrimeAttack(Actor* aWitness, Actor* aTarget, int32_t aAggression, uint8_t aFlags)
{
    if (s_role == ICrimeBridge::Role::Host && OtherPlayer(aTarget) && CriminalInterest(aWitness))
    {
        const ScopedSet scope(t_criminal, aTarget);
        // Native player-only crime branches (including unaggressive victims and
        // guards) apply to every party body, using that body's detection/knowledge.
        return RealCrimeAttack(aWitness, PlayerCharacter::Get(), aAggression, aFlags);
    }
    return RealCrimeAttack(aWitness, aTarget, aAggression, aFlags);
}

Hooks::TrampolineOf<37667> RealCrimeReaction;
int32_t HookCrimeReaction(Actor* aWitness, Actor* aTarget, bool aIgnoreCrime)
{
    const auto normal = RealCrimeReaction(aWitness, aTarget, aIgnoreCrime);
    if (s_role != ICrimeBridge::Role::Host || normal == 1 || !OtherPlayer(aTarget) || !CriminalInterest(aWitness))
        return normal;
    auto* player = PlayerCharacter::Get();
    if (!player || !player->currentProcess)
        return normal;
    // Copies skip knowledge caching, so adapt the underlying computation used
    // by both direct queries and cache refresh. This is also safe under the
    // knowledge-array read lock: it never calls ShouldAttack or inserts knowledge.
    return RealCrimeReaction(aWitness, player, aIgnoreCrime);
}

struct PayGold : Hooks::Detour<37511>
{
    static uintptr_t Hook(TESObjectREFR* aPlayer, TESObjectREFR* aContainer, uint32_t aGold)
    {
        // 37511 uses only TESObjectREFR's extra inventory, so a guest NPC is a valid payer.
        return Real(t_payer && aPlayer == PlayerCharacter::Get() ? t_payer : aPlayer, aContainer, aGold);
    }
};

// 16120 (from, to, owner filter, every stolen item, show the removal): the 4th is a form, not a count (read in IDA).
struct Confiscate : Hooks::Detour<16120>
{
    static uintptr_t Hook(ExtraContainerChanges::Data* aItems, TESObjectREFR* aFrom, TESObjectREFR* aTo, TESForm* aOwner,
                         bool aStolen, bool aShow)
    {
        if (t_warned && aFrom == PlayerCharacter::Get())
        {
            // The warning's given-back (procedure 40): only the guest's game knows which of its items the owner owns.
            CrimeConfiscation due{.Actor = t_warned->formID};
            due.Owner = aOwner ? ToSession(aOwner->formID).value_or(GameId{}) : GameId{};
            if (aTo && Cast<Actor>(aTo))
                due.ToActor = aTo->formID;
            else if (aTo)
                due.To = ToSession(aTo->formID).value_or(GameId{});
            std::lock_guard lock(s_mutex);
            s_confiscations.push_back(due);
            return 0;
        }
        if (t_payer && aFrom == PlayerCharacter::Get())
            return 0; // The chooser's own inventory retains stolen ownership; copies need not.
        return aItems ? Real(aItems, aFrom, aTo, aOwner, aStolen, aShow) : 0;
    }

    // Skyrim's own removal, past this hook (CrimeBridge::Confiscate).
    static uintptr_t Plain(ExtraContainerChanges::Data* aItems, TESObjectREFR* aFrom, TESObjectREFR* aTo, TESForm* aOwner,
                         bool aStolen, bool aShow)
    {
        return Real(aItems, aFrom, aTo, aOwner, aStolen, aShow);
    }
};

// The steal warning (crime.md, "The steal warning"): StartStealWarning (37556) and its step (procedure 40, 39673)
// name g_thePlayer; for a guest's theft each call below gets the guest's copy in its place.
using TSetLocation = uintptr_t(void*, TESObjectREFR*);
using TSetTarget = uint32_t(PackageTarget*, TESObjectREFR*);
using TIsFacing = bool(Actor*, TESObjectREFR*);
using TTurnBody = uintptr_t(Actor*, const NiPoint3*, float);
using TGetHandle = uint32_t*(uint32_t*, TESObjectREFR*);
using TSay = uintptr_t(void*, Actor*, uint32_t, uint32_t, TESObjectREFR*, uintptr_t, uintptr_t, uintptr_t, uintptr_t,
                       uintptr_t);
using TPlayAction = bool(void*, Actor*, uint32_t, TESForm*, TESObjectREFR*);
TSetLocation* RealWarningLocation{};
TSetTarget* RealWarningTarget{};
TIsFacing* RealWarnIsFacing{};
TTurnBody* RealWarnTurnBody{};
TGetHandle* RealWarnHandle{};
TSay* RealWarnSay{};
TPlayAction* RealWarnAction{};

TESObjectREFR* Warned(TESObjectREFR* aPassed, Actor* aCopy) noexcept
{
    return CrimeRules::Warned<TESObjectREFR*>(aPassed, PlayerCharacter::Get(), aCopy);
}

uintptr_t WarningLocation(void* aLocation, TESObjectREFR* aRef)
{
    return RealWarningLocation(aLocation, Warned(aRef, t_criminal));
}

uint32_t WarningTarget(PackageTarget* aTarget, TESObjectREFR* aRef)
{
    TESObjectREFR* pWarned = Warned(aRef, t_criminal);
    if (pWarned != aRef)
        spdlog::info("Steal warning: to the guest's copy {:X}", pWarned->formID);
    return RealWarningTarget(aTarget, pWarned);
}

bool WarnIsFacing(Actor* aActor, TESObjectREFR* aRef)
{
    return RealWarnIsFacing(aActor, Warned(aRef, t_warned));
}

uintptr_t WarnTurnBody(Actor* aActor, const NiPoint3* aPoint, float aSpeed)
{
    return RealWarnTurnBody(aActor, t_warned ? &t_warned->position : aPoint, aSpeed);
}

uint32_t* WarnHandle(uint32_t* aHandle, TESObjectREFR* aRef)
{
    return RealWarnHandle(aHandle, Warned(aRef, t_warned));
}

uintptr_t WarnSay(void* aProcess, Actor* aActor, uint32_t aKind, uint32_t aTopic, TESObjectREFR* aTarget, uintptr_t a6,
                  uintptr_t a7, uintptr_t a8, uintptr_t a9, uintptr_t a10)
{
    return RealWarnSay(aProcess, aActor, aKind, aTopic, Warned(aTarget, t_warned), a6, a7, a8, a9, a10);
}

bool WarnAction(void* aProcess, Actor* aActor, uint32_t aAction, TESForm* aBase, TESObjectREFR* aTarget)
{
    return RealWarnAction(aProcess, aActor, aAction, aBase, Warned(aTarget, t_warned));
}

// The guest's copy the running steal warning targets (37556 sets its PackageTarget), else none.
Actor* WarnedCopy(AIProcess* apProcess) noexcept
{
    ENGINE_FUNCTION(running, 39155);
    const auto* package = apProcess ? running(apProcess) : nullptr;
    if (!package || package->packType != TESPackage::kStealWarning || !package->packTarget ||
        package->packTarget->targetType != 0)
        return nullptr;
    auto* actor = Cast<Actor>(TESObjectREFR::GetByHandle(package->packTarget->handle));
    return OtherPlayer(actor) ? actor : nullptr;
}

struct WarningStep : Hooks::Detour<39673>
{
    static void Hook(AIProcess* apProcess, Actor* apActor)
    {
        const ScopedSet<Actor*> cWarned(t_warned, s_role == ICrimeBridge::Role::Host ? WarnedCopy(apProcess) : nullptr);
        Real(apProcess, apActor);
    }
};

// Swaps the call at aOffset into function aFunction when it calls aCallee, else logs and leaves it.
template <class T> void SwapWarningCall(uint32_t aFunction, uint32_t aOffset, uint32_t aCallee, T*& aReal, T* aHook)
{
    const VersionDbPtr<uint8_t> function(aFunction);
    const VersionDbPtr<uint8_t> callee(aCallee);
    uint8_t* pCall = function.Get() + aOffset;
    if (*pCall != 0xE8 || pCall + 5 + *reinterpret_cast<const int32_t*>(pCall + 1) != callee.Get())
    {
        spdlog::error("CrimeBridge: {}+{:X} does not call {}: a guest's steal warning goes to the host's player",
                      aFunction, aOffset, aCallee);
        return;
    }
    Hooks::SwapCall(pCall, aReal, aHook);
}

struct PayFine : Hooks::Detour<40659>
{
    static void Hook(PlayerCharacter* aPlayer, TESFaction* aFaction, bool aJail, bool aStolen)
    {
        if (s_role == ICrimeBridge::Role::Guest)
        {
            if (aFaction)
                if (auto faction = ToSession(aFaction->formID))
                {
                    CrimeRequest request;
                    request.Action = CrimeAction::PayFine;
                    request.Target = *faction;
                    request.GoToJail = aJail;
                    request.RemoveStolenItems = aStolen;
                    Queue(std::move(request));
                }
            return;
        }
        Actor* payer =
            s_role == ICrimeBridge::Role::Host ? Cast<Actor>(TESForm::GetById(GuestScripts::NativeGuest())) : nullptr;
        const ScopedSet<Actor*> cPayer(t_payer, OtherPlayer(payer) ? payer : nullptr);
        Real(aPlayer, aFaction, aJail, aStolen);
        if (s_role == ICrimeBridge::Role::Host)
        {
            // PayFine ends the real player's alarm. Resolve the same alarm/combat on
            // every guest body too; their fights are not stored on the host's body.
            ENGINE_FUNCTION(reset, 37668);
            reset(PlayerCharacter::Get(), true);
            if (auto* processes = ProcessLists::Get())
            {
                for (const auto handle : processes->highActorHandleArray)
                    if (auto* actor = Cast<Actor>(TESObjectREFR::GetByHandle(handle)); OtherPlayer(actor))
                    {
                        processes->StopCombatAndAlarmOnActor(actor, false);
                        reset(actor, true);
                    }
                // That hold's NPCs fighting a party body: 41340 dropped it as their target, the party rule must not give it back.
                std::lock_guard lock(s_mutex);
                for (const auto handle : processes->highActorHandleArray)
                    if (auto* actor = Cast<Actor>(TESObjectREFR::GetByHandle(handle));
                        actor && actor != PlayerCharacter::Get() && !OtherPlayer(actor) && actor->GetCrimeFaction() == aFaction)
                        if (auto* target = actor->GetCombatTarget(); target == PlayerCharacter::Get() || OtherPlayer(target))
                            s_finedFighters.push_back(actor->formID);
            }
        }
        if (t_payer && aFaction && aStolen)
            if (auto faction = ToSession(aFaction->formID))
            {
                std::lock_guard lock(s_mutex);
                s_confiscations.push_back({t_payer->formID, *faction});
            }
    }
};

void UpdateGuestTrespass(Actor* aActor)
{
    if (s_role != ICrimeBridge::Role::Host || !OtherPlayer(aActor))
        return;
    // The NPC-safe part of 37578. Never run PlayerCharacter's 42676 on an NPC.
    ENGINE_FUNCTION(owner, 18905);
    ENGINE_FUNCTION(extra, 11723);
    ENGINE_FUNCTION(clear, 11942);
    ENGINE_FUNCTION(create, 42678);
    ENGINE_FUNCTION(add, 11635);
    static const VersionDbPtr<uint32_t> warningTime(371115);
    TESObjectCELL* cell = aActor->GetParentCellEx();
    // Property permissions belong to the party's player. A copy's created NPC base
    // is not base 7, so checking it directly mislabels the party's own home.
    if (cell && cell->IsTrespassing(PlayerCharacter::Get()))
    {
        aActor->flags2 |= 0x1000;
        if (!extra(&aActor->extraData))
            if (void* memory = Memory::Allocate(256))
                add(&aActor->extraData, create(memory, aActor, owner(cell), *warningTime.Get()));
    }
    else
    {
        aActor->flags2 &= ~0x1000u;
        clear(&aActor->extraData);
    }
}

Hooks::Initializer s_hooks([] {
    const HookGate gate(__FILE__);
    Hooks::Install<Steal>();
    Hooks::Install<Pickpocket>();
    Hooks::Install<Assault>();
    Hooks::Install<GetCrimeGold>();
    Hooks::Install<KnownCrime>();
    Hooks::Install<Murder>();
    Hooks::Install<Werewolf>();
    Hooks::Install<Trespass>();
    Hooks::Install<ProcessKnowledge>();
    Hooks::Install<PayFine>();
    Hooks::Install<PayGold>();
    Hooks::Install<Confiscate>();
    Hooks::Install<LockOpen>();
    Hooks::Install<LockCrime>();
    Hooks::Install<ContainerTake>();
    Hooks::Install<ReportCrime>();
    Hooks::Install<SetPendingCrime>();
    Hooks::Install<ProcessPendingCrime>();
    Hooks::Install<FindKnowledgeState>();
    // The same offsets on 1.7.104 and 1.6.1170 (read in IDA, compared on both); the callees by Address Library ID.
    SwapWarningCall(37556, 0xF0, 29811, RealWarningLocation, &WarningLocation);
    SwapWarningCall(37556, 0x13A, 29855, RealWarningTarget, &WarningTarget);
    SwapWarningCall(39673, 0x1CB, 37250, RealWarnIsFacing, &WarnIsFacing);
    SwapWarningCall(39673, 0x207, 37811, RealWarnTurnBody, &WarnTurnBody);
    SwapWarningCall(39673, 0x250, 12325, RealWarnHandle, &WarnHandle);
    SwapWarningCall(39673, 0x29C, 39333, RealWarnSay, &WarnSay);
    SwapWarningCall(39673, 0x2C8, 39255, RealWarnAction, &WarnAction);
    Hooks::Install<WarningStep>();
});
} // namespace

CrimeBridge::~CrimeBridge()
{
    SetRole(Role::Offline);
}

void CrimeBridge::UpdatePlayers(std::span<const uint32_t> aActorFormIds) noexcept
{
    const auto state = ReadGold();
    const bool changed = state != m_reactionState || !std::ranges::equal(aActorFormIds, m_players);
    ENGINE_FUNCTION(reset, 37668);
    const auto* player = PlayerCharacter::Get();
    if (!player)
        return;
    for (const auto id : aActorFormIds)
        if (auto* actor = Cast<Actor>(TESForm::GetById(id)); OtherPlayer(actor))
        {
            // The shared attack-on-sight flag is read on NPC targets too (37534).
            const bool cAttackChanged = ((actor->flags2 ^ player->flags2) & 0x8000u) != 0;
            if (cAttackChanged)
                actor->flags2 = (actor->flags2 & ~0x8000u) | (player->flags2 & 0x8000u);
            if (changed || cAttackChanged)
                reset(actor, true); // all observers discard cached crime reactions, including after a pardon
            UpdateGuestTrespass(actor); // copies skip the native UpdateAI that normally maintains this
        }
    m_reactionState = state;
    m_players.assign(aActorFormIds.begin(), aActorFormIds.end());
}

void CrimeBridge::SetRole(Role aRole) noexcept
{
    if (aRole != Role::Offline && !s_reactionHooksAttempted)
    {
        // Combat/PartyAggro.cpp already owns 37534/37667 for friendly hits. Chain beneath
        // those hooks after startup so their entries and early returns survive.
        s_reactionHooksAttempted = true;
        const HookGate gate(__FILE__);
        const bool installed = Hooks::Chain<37534>(RealCrimeAttack, HookCrimeAttack, "HookCrimeAttack");
        if (!installed)
            spdlog::error("Party crime: could not install the guest crime attack adapter");
        if (!Hooks::Chain<37667>(RealCrimeReaction, HookCrimeReaction, "HookCrimeReaction"))
            spdlog::error("Party crime: could not install the guest crime reaction adapter");
    }
    if (s_role.exchange(aRole) != aRole)
    {
        std::lock_guard lock(s_mutex);
        s_actions.clear();
        s_confiscations.clear();
        s_reports.clear();
        s_finedFighters.clear();
        s_containerItems.clear();
        s_caughtLock = 0;
        {
            std::lock_guard pendingLock(s_pendingMutex);
            s_pending.Clear();
        }
        m_reactionState.clear();
        m_players.clear();
    }
}

std::vector<uint32_t> CrimeBridge::TakeFinedFighters() noexcept
{
    std::lock_guard lock(s_mutex);
    return std::exchange(s_finedFighters, {});
}

std::vector<CrimeReport> CrimeBridge::TakeReports() noexcept
{
    std::lock_guard lock(s_mutex);
    return std::exchange(s_reports, {});
}

void CrimeBridge::ShowReport(const CrimeReport& acReport) noexcept
{
    // 37679's line: "%d %s %s", the bounty, sAddCrimeGold (378208), the faction's name; queued (SendHUDMessage 52933).
    POINTER_SKYRIMSE(Setting, s_addCrimeGold, 378208);
    const auto* pFaction = TESForm::GetById(ToGame(acReport.Faction));
    const char* pName = pFaction ? pFaction->GetName() : nullptr;
    if (!pName || !acReport.Bounty)
        return;
    const auto cLine = std::format("{} {} {}", acReport.Bounty, reinterpret_cast<const char*>(s_addCrimeGold.Get()->data), pName);
    Utils::ShowHudMessage(cLine, true);
}

std::vector<CrimeRequest> CrimeBridge::TakeActions() noexcept
{
    std::lock_guard lock(s_mutex);
    return std::exchange(s_actions, {});
}

std::vector<CrimeGold> CrimeBridge::ReadGold() const noexcept
{
    std::vector<CrimeGold> rows;
    if (auto* player = PlayerCharacter::Get())
    {
        const auto& map = Gold(player);
        if (map.Entries)
            for (uint32_t i = 0; i < map.Capacity; ++i)
            {
                const auto& entry = map.Entries[i];
                // Native clears retain an empty map entry. Omit it so an old guest
                // entry does not make an empty host snapshot look different every frame.
                if (entry.Next && entry.Faction &&
                    (entry.Value.Violent || entry.Value.NonViolent || entry.Value.NonViolentInfamy ||
                     entry.Value.ViolentInfamy || PlayerEnemy(entry.Faction)))
                    if (auto faction = ToSession(entry.Faction->formID))
                        rows.push_back({*faction, entry.Value.Violent, entry.Value.NonViolent,
                                        entry.Value.NonViolentInfamy, entry.Value.ViolentInfamy, PlayerEnemy(entry.Faction)});
            }
        // Scripted faction hostility can exist without any gold-map entry.
        for (auto* faction : CrimeFactions())
            if (PlayerEnemy(faction) && !FindGold(player, faction))
                if (auto id = ToSession(faction->formID))
                    rows.push_back({*id, 0, 0, 0, 0, true});
    }
    std::ranges::sort(rows, {}, [](const CrimeGold& aRow) { return ToGame(aRow.Faction); });
    return rows;
}

void CrimeBridge::ApplyGold(const std::vector<CrimeGold>& aRows) noexcept
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return;
    using TSet = void(PlayerCharacter*, TESFaction*, bool, uint32_t);
    auto set = reinterpret_cast<TSet**>(*reinterpret_cast<uintptr_t**>(player))[0xB5];
    const auto previous = ReadGold();
    for (const auto& row : previous)
        if (std::ranges::none_of(aRows, [&](const CrimeGold& aRow) { return aRow.Faction == row.Faction; }))
        {
            auto* faction = Cast<TESFaction>(TESForm::GetById(ToGame(row.Faction)));
            if (row.Violent)
                set(player, faction, true, 0);
            if (row.NonViolent)
                set(player, faction, false, 0);
            if (auto* value = FindGold(player, faction))
                value->NonViolentInfamy = value->ViolentInfamy = 0;
            if (row.PlayerEnemy)
                faction->SetPlayerEnemy(false);
        }
    for (const auto& row : aRows)
        if (auto* faction = Cast<TESFaction>(TESForm::GetById(ToGame(row.Faction))))
        {
            auto it = FindGold(player, faction);
            if (!it || it->Violent != row.Violent)
                set(player, faction, true, row.Violent);
            it = FindGold(player, faction);
            if (!it || it->NonViolent != row.NonViolent)
                set(player, faction, false, row.NonViolent);
            it = FindGold(player, faction);
            if (it)
            {
                it->NonViolentInfamy = row.NonViolentInfamy;
                it->ViolentInfamy = row.ViolentInfamy;
            }
            if (PlayerEnemy(faction) != row.PlayerEnemy)
                faction->SetPlayerEnemy(row.PlayerEnemy);
        }
}

bool CrimeBridge::PartyIsCriminalTo(uint32_t aActorFormId) const noexcept
{
    return CriminalInterest(Cast<Actor>(TESForm::GetById(aActorFormId)));
}

void CrimeBridge::AskWitnesses(const CopyActor& acActor) noexcept
{
    const uint32_t cActorFormId = acActor.FormId();
    // 41408 reads each high actor's fresh state (37758), which queues an update for a stale one.
    uint32_t seeing{};
    if (auto* actor = Cast<Actor>(TESForm::GetById(cActorFormId)))
        ProcessLists::Get()->RequestHighestDetectionLevelAgainstActor(actor, seeing);
}

bool CrimeBridge::Judge(const CopyActor& acActor, const CrimeRequest& aRequest) noexcept
{
    const uint32_t cActorFormId = acActor.FormId();
    auto* actor = Cast<Actor>(TESForm::GetById(cActorFormId));
    auto* player = PlayerCharacter::Get();
    if (!player || !OtherPlayer(actor) || !actor->currentProcess)
        return false;
    if (aRequest.Action == CrimeAction::PayFine)
    {
        auto* faction = Cast<TESFaction>(TESForm::GetById(ToGame(aRequest.Target)));
        auto* gold = TESForm::GetById(0xF);
        ENGINE_FUNCTION(get, 40641);
        if (!faction || !gold || actor->GetItemCountInInventory(gold) < get(player, faction))
            return false;
        const GuestScripts::ScopedCause cause(cActorFormId);
        ::PayFine::Hook(player, faction, aRequest.GoToJail, aRequest.RemoveStolenItems);
        return false;
    }
    auto* target = Cast<TESObjectREFR>(TESForm::GetById(
        aRequest.TargetActor ? Utils::GetFormIdBySessionId(aRequest.TargetActor) : ToGame(aRequest.Target)));
    auto* item = TESForm::GetById(ToGame(aRequest.Item));
    auto* targetActor = Cast<Actor>(target);
    const auto cChecks = CrimeRules::ChecksFor(aRequest.Action, targetActor != nullptr);
    // An owner actor named from the high-process list (41382): still loaded here.
    if (!target || (cChecks.SameCell && target->GetParentCellEx() != actor->GetParentCellEx()) ||
        (!cChecks.SameCell && !targetActor->currentProcess))
    {
        spdlog::info("Party crime: actor {:X}, action {}: its target is {} here", cActorFormId,
                     static_cast<uint32_t>(aRequest.Action), target ? "elsewhere" : "not");
        return false;
    }
    // Recheck permission in the host's world; the guest's ownership information can be stale.
    if (cChecks.Ownership && target->IsAnOwner(player, true, false))
    {
        spdlog::info("Party crime: actor {:X}, action {}, target {:X}: the party owns it", cActorFormId,
                     static_cast<uint32_t>(aRequest.Action), target->formID);
        return false;
    }
    const ScopedSet scope(t_criminal, actor);
    const GuestScripts::ScopedCause cause(cActorFormId);
    if (aRequest.Action == CrimeAction::ContainerTheft)
    {
        ENGINE_FUNCTION(value, 16045);
        ENGINE_FUNCTION(destroy, 11573);
        uint64_t total{};
        for (const auto& line : aRequest.Items)
        {
            auto* form = TESForm::GetById(ItemForm(line.Item.BaseId));
            if (!form || line.Item.Count <= 0)
                return false;
            std::vector<GameList<ExtraDataList>> nodes(line.Owners.size());
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                auto* extra = i == 0 ? ItemCalls::GetExtraDataFromItem(line.Item) : nullptr;
                if (!extra)
                    extra = ExtraDataList::New();
                extra->SetOwner(TESForm::GetById(ToGame(line.Owners[i].Owner)));
                extra->SetCount(static_cast<uint16_t>(line.Owners[i].Count));
                nodes[i].entry = {extra, i + 1 < nodes.size() ? &nodes[i + 1].entry : nullptr};
            }
            ExtraContainerChanges::Entry entry{form, nodes.empty() ? nullptr : nodes.data(), line.Item.Count, {}};
            total += std::max(1u, value(target, &entry, line.Item.Count, line.Taking));
            for (const auto& node : nodes)
            {
                destroy(node.entry.data, true);
                Memory::Free(node.entry.data);
            }
            if (total > 0x7FFFFFFF)
                return false;
        }
        spdlog::info("Party crime: actor {:X}, container theft, target {:X}, value {}", cActorFormId, target->formID, total);
        if (total)
            ::Steal::Plain(player, target, nullptr, 0, static_cast<int32_t>(total), target->GetOwner(), aRequest.AllowWarning);
        return false;
    }
    if (aRequest.Action == CrimeAction::Pickpocket)
    {
        spdlog::info("Party crime: actor {:X}, caught pickpocketing {:X}", cActorFormId, target->formID);
        if (targetActor)
            ::Pickpocket::Plain(player, targetActor, nullptr, 0);
        return false;
    }
    if (!aRequest.Count)
        return false;
    if (aRequest.Action == CrimeAction::Lockpick)
    {
        // 51981 reads only its menu's reported flag (LockpickMenu); all other inputs are the target
        // and native player/crime state. Keep its native detection, perks and jail-escape rules.
        CrimeEngine::LockpickMenu state;
        static const VersionDbPtr<TESObjectREFR*> lockTarget(406271);
        auto* previous = std::exchange(*lockTarget.Get(), target);
        const bool reported = ::LockCrime::Plain(&state);
        *lockTarget.Get() = previous;
        return reported;
    }
    if (!item || aRequest.Count > 0x7FFFFFFFu)
        return false;
    spdlog::info("Party crime: actor {:X}, action {}, target {:X}, count {}", cActorFormId,
                 static_cast<uint32_t>(aRequest.Action), target->formID, aRequest.Count);
    // A created item's target is its owner actor (40533), whose own owner is not the item's.
    auto* given = aRequest.Owner ? TESForm::GetById(ToGame(aRequest.Owner)) : nullptr;
    if (aRequest.Action == CrimeAction::Theft)
        ::Steal::Plain(player, target, item, static_cast<int32_t>(aRequest.Count), 0, CrimeRules::AlarmOwner(given, target->GetOwner()),
                  aRequest.AllowWarning);
    return false;
}

void CrimeBridge::LockCaught(uint32_t aAttempt) noexcept
{
    s_caughtLock = aAttempt;
}

std::vector<CrimeConfiscation> CrimeBridge::TakeConfiscations() noexcept
{
    std::lock_guard lock(s_mutex);
    return std::exchange(s_confiscations, {});
}

void CrimeBridge::Confiscate(const CrimeConfiscation& acDue) noexcept
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return;
    auto* faction = Cast<TESFaction>(TESForm::GetById(ToGame(acDue.Faction)));
    if (!faction)
        return;
    // PayFine 40659's faction stolen-goods chest, read from the same native field.
    auto* chest = reinterpret_cast<CrimeEngine::Faction*>(faction)->StolenContainer;
    if (chest)
        ::Confiscate::Plain(player->GetContainerChanges(), player, chest, nullptr, true, false);
}
