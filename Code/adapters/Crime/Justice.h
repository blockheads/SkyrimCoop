#pragma once
#include <Events.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <adapters/Combat/Fighting.h>
#include <atomic>
#include <crime/CrimeCallTypes.h>
#include <crime/CrimePort.h>

struct Skills;
namespace Coop::Native
{
struct CrimeGoldEvent;
class Justice final : public CrimePort, private BSTEventSink<CrimeGoldEvent>
{
  public:
    Justice(Fighting& aCombat, bool (*aCanAct)(), void (*aServe)(Skills**, int32_t))
        : m_combat(aCombat), m_canAct(aCanAct), m_serve(aServe)
    {
    }
    void Publish(std::shared_ptr<CrimeCallbacks> aInput, const CopyView& aView) override;
    void Clear(const CrimeCallbacks& aInput) override;
    void Detach();
    void Changed() const;
    bool Enemy(TESFaction* apFaction, Engine::SignatureOf<24504>* apReal) const;
    void Maintain(ActorLife aCopy, bool aChanged, bool aDetect) override;
    PartyCrime Read() const override;
    void Apply(const PartyCrime& aPrevious, const PartyCrime& aCurrent) override;
    void Show(BountyLine aLine) override;
    void Caught(uint32_t aOpening) override;
    bool LoseProgress(int32_t aBounty) override;
    void FailedDeposit(const HolderTarget& aTarget, const Quantity& aDue) override;
    void Steal(const Theft& aDeed) override;
    void Pickpocket(ActorLife aPlayer, ActorLife aVictim) override;
    bool TryLock(ActorLife aPlayer, uint32_t aLock) override;

    void StealAlarm(Actor* apActor, TESObjectREFR* apRef, TESForm* apItem, int32_t aCount, int32_t aTotal,
                    TESForm* apOwner, bool aWarn, Engine::SignatureOf<37422>* apReal) const;
    void CaughtPicking(PlayerCharacter* apPlayer, TESObjectREFR* apVictim, TESForm* apItem, int32_t aCount,
                       Engine::SignatureOf<37423>* apReal) const;
    void Assault(Actor* apVictim, Actor* apAttacker, bool aHostile, uint32_t aValue,
                 Engine::SignatureOf<37425>* apReal) const;
    void Murder(Actor* apVictim, Actor* apAttacker, Engine::SignatureOf<37426>* apReal) const;
    void Trespass(Actor* apActor, TESObjectREFR* apRef, TESForm* apOwner, uint32_t aCrime,
                  Engine::SignatureOf<37427>* apReal) const;
    void Werewolf(Actor* apWitness, Actor* apActor, Engine::SignatureOf<37428>* apReal) const;
    uint32_t CrimeGold(Actor* apActor, TESFaction* apFaction, Engine::SignatureOf<37379>* apReal) const;
    bool Known(ProcessLists* apProcesses, TESObjectREFR* apVictim, TESObjectREFR* apCriminal, Actor* apWitness,
               uint32_t aType, int32_t aUnknown, int32_t aDay, Engine::SignatureOf<41354>* apReal) const;
    void Report(Actor* apActor, CrimeEngine::Crime* apCrime, Engine::SignatureOf<37679>* apReal) const;
    void* Knowledge(void* apProcess, Actor* apWitness, Actor* apTarget, Engine::SignatureOf<39515>* apReal) const;
    int32_t Detection(Actor* apWitness, Actor* apTarget, uint32_t aPriority, Engine::SignatureOf<37764>* apReal) const;
    void* Assigned(AIProcess* apProcess, void* apCrime, Engine::SignatureOf<39557>* apReal) const;
    void* Judge(AIProcess* apProcess, Actor* apWitness, Engine::SignatureOf<39631>* apReal) const;
    void Warning(AIProcess* apProcess, Actor* apActor, Engine::SignatureOf<39673>* apReal) const;
    void Fine(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTravel, bool aStolen,
              Engine::SignatureOf<40659>* apReal) const;
    uintptr_t Prison(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTake, bool aFlag,
                     Engine::SignatureOf<40655>* apReal) const;
    uintptr_t Seize(ExtraContainerChanges::Data* apItems, TESObjectREFR* apFrom, TESObjectREFR* apTo, TESForm* apOwner,
                    bool aAll, bool aShow, Engine::SignatureOf<16120>* apReal) const;
    uintptr_t OpenLock(TESObjectREFR* apRef, Engine::SignatureOf<51959>* apReal) const;
    bool LockCrime(void* apMenu, Engine::SignatureOf<51981>* apReal) const;
    static TESObjectREFR* Warned(TESObjectREFR* apPassed, bool aStart);
    static const NiPoint3* Turn(const NiPoint3* apPoint);
    static bool Payment(TESObjectREFR* apFrom, TESObjectREFR* apTo, uint32_t aCost);
    bool Sentence(int32_t aBounty) const;
    bool Attack(Actor* apActor, Actor* apOther, int32_t aAggression, uint8_t aFlags,
                Engine::SignatureOf<37534>* apReal) const;
    int32_t Reaction(Actor* apActor, Actor* apOther, bool aIgnore, Engine::SignatureOf<37667>* apReal) const;

  private:
    void Listen(bool aEnable);
    BSTEventResult OnEvent(const CrimeGoldEvent*, const EventDispatcher<CrimeGoldEvent>*) override;
    static Actor* WarnedThief();
    static WarningTarget Recipient(TESObjectREFR* apPassed, bool aStart);
    struct CrimeWorld
    {
        std::shared_ptr<CrimeCallbacks> input;
        bool host{};
        std::atomic<uint32_t> opening, caught;
    };
    [[nodiscard]] bool Copy(const Actor* apActor) const;
    [[nodiscard]] Suspect Identify(const Actor* apActor) const;
    [[nodiscard]] ActorLife Body(const Actor* apActor, bool aPlayer) const;
    [[nodiscard]] Accusation Accuse(Actor* apVictim, Actor* apAttacker, Actor* apPlayer) const;
    [[nodiscard]] bool Grudge(Actor* apWitness, Actor* apTarget) const;
    [[nodiscard]] FinePaid FightingParty(TESFaction* apFaction) const;
    void StopFighting() const;
    uint64_t m_failedDeposits{};
    Fighting& m_combat;
    bool (*m_canAct)();
    void (*m_serve)(Skills**, int32_t);
    std::atomic<std::shared_ptr<CrimeWorld>> m_world;
    std::shared_ptr<CrimeCallbacks> m_bound;
};
} // namespace Coop::Native
