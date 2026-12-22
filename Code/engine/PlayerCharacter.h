#pragma once

#include <Actor.h>
#include <RuntimeVersion.h>
#include <Misc/TintMask.h>
#include <Forms/ActorValueInfo.h>

struct TESWorldSpace;
struct TESObjectCELL;

// CommonLibSSE-NG PLAYER_TARGET_LOC, copied by 40442 (AE 1.6.1170).
struct PlayerTargetLocation
{
    TESWorldSpace* World;
    TESObjectCELL* Interior;
    NiPoint3 Position;
    NiPoint3 Angle;
    void (*Arrival)(int64_t);
    int64_t ArrivalData;
    uint32_t Furniture;
    uint32_t FastTravelMarker;
    bool ResetWeather;
    bool AutoSave;
    bool Valid;
    uint8_t Pad43;
    uint32_t Pad44;
};
static_assert(sizeof(PlayerTargetLocation) == 0x48);
static_assert(offsetof(PlayerTargetLocation, Position) == 0x10);
static_assert(offsetof(PlayerTargetLocation, Valid) == 0x42);

struct Skills
{
    enum Skill : std::uint32_t
    {
        kOneHanded = 0,
        kTwoHanded = 1,
        kArchery = 2,
        kBlock = 3,
        kSmithing = 4,
        kHeavyArmor = 5,
        kLightArmor = 6,
        kPickpocket = 7,
        kLockpicking = 8,
        kSneak = 9,
        kAlchemy = 10,
        kSpeech = 11,
        kAlteration = 12,
        kConjuration = 13,
        kDestruction = 14,
        kIllusion = 15,
        kRestoration = 16,
        kEnchanting = 17,
        kTotal
    };

    static Skill GetSkillFromActorValue(int32_t aActorValue) noexcept
    {
        switch (aActorValue)
        {
        case ActorValueInfo::kOneHanded: return kOneHanded;
        case ActorValueInfo::kTwoHanded: return kTwoHanded;
        case ActorValueInfo::kMarksman: return kArchery;
        case ActorValueInfo::kBlock: return kBlock;
        case ActorValueInfo::kSmithing: return kSmithing;
        case ActorValueInfo::kHeavyArmor: return kHeavyArmor;
        case ActorValueInfo::kLightArmor: return kLightArmor;
        case ActorValueInfo::kPickpocket: return kPickpocket;
        case ActorValueInfo::kLockpicking: return kLockpicking;
        case ActorValueInfo::kSneak: return kSneak;
        case ActorValueInfo::kAlchemy: return kAlchemy;
        case ActorValueInfo::kSpeechcraft: return kSpeech;
        case ActorValueInfo::kAlteration: return kAlteration;
        case ActorValueInfo::kConjuration: return kConjuration;
        case ActorValueInfo::kDestruction: return kDestruction;
        case ActorValueInfo::kIllusion: return kIllusion;
        case ActorValueInfo::kRestoration: return kRestoration;
        case ActorValueInfo::kEnchanting: return kEnchanting;
        default: return kTotal;
        }
    }

    struct SkillData
    {
        float level;
        float xp;
        float levelThreshold;
    };
    static_assert(sizeof(SkillData) == 0xC);

    float xp;
    float levelThreshold;
    SkillData skills[Skill::kTotal];
    uint32_t legendaryLevels[Skill::kTotal];
};

struct TESQuest;
struct QuestStageItem;
struct TESTopicInfo;
struct BGSPerk;

struct PlayerCharacter : Actor
{
    static constexpr FormType Type = FormType::Character;

    static PlayerCharacter* Get() noexcept;

    const GameArray<TintMask*>& GetTints() const noexcept;
    // CenterOnCell_Impl (40437): all `coc` does; from the main menu it starts a new world there. Editor ID or cell.
    bool CenterOnCell(const char* acpEditorId, TESObjectCELL* apCell) noexcept;
    // Its kill in the statistics' own sink (37011). No other listener of a kill hears it.
    void CountKill(Actor& aVictim) noexcept;
    // baseTints again from its race's tint layers for its sex, at their default colours (40696, as the race menu).
    void RebuildTintMasks() noexcept;

    // TODO: there's an in game function for this in fallout 4, maybe also for skyrim?
    void SetDifficulty(const int32_t aDifficulty, bool aForceUpdate = true, bool aExpectGameDataLoaded = true) noexcept;

    float GetSkillExperience(Skills::Skill aSkill) const noexcept { return aSkill < Skills::kTotal ? (*pSkills)->skills[aSkill].xp : 0.f; }

    // Its AI drives it, as Game.SetPlayerAIDriven does (40586): it runs its package, its controls let go of it.
    void SetAIDriven(bool aDriven) noexcept;

    struct Objective
    {
        BSFixedString name;
        TESQuest* quest;
    };

    struct ObjectiveInstance
    {
        Objective* instance;
        uint64_t instanceCount;
    };

    // A perk the player has, at its rank (CommonLibSSE-NG PerkRankData; saved by PlayerCharacter::SaveGame, vtable 0x0E).
    struct PerkRank
    {
        BGSPerk* perk;
        uint8_t rank;
    };

    uint8_t pad1[0x4B8 + SkyrimRuntime::PlayerShift - sizeof(Actor)];
    GameArray<PerkRank*> perkRanks; // CommonLib addedPerks: what PlayerCharacter::AddPerk (40681) adds
    uint8_t pad4D0[0x578 - 0x4D0];
    GameList<QuestStageItem> journal; // 40509 pushes the newest entry at the head.
    GameArray<ObjectiveInstance> objectives;
    uint8_t pad5A0[0x648 - 0x5A0];
    PlayerTargetLocation queuedTarget;
    // The Activate grab's springs (CommonLibSSE grabSpring, BSTSmallArray<hkRefPtr<bhkMouseSpringAction>, 4>):
    // UpdateGrab 40556 reads the first, inline while the capacity's top bit is set.
    struct GrabSprings
    {
        int32_t capacity;
        uint32_t pad04;
        union
        {
            struct bhkMouseSpringAction** heap;
            struct bhkMouseSpringAction* local[4];
        };
        uint32_t size;
        uint32_t pad2C;

        // Empty outside a grab: a load's DestroyMouseSprings finds unset storage.
        [[nodiscard]] const bhkMouseSpringAction* First() const noexcept
        {
            if (!size)
                return nullptr;
            if (capacity >= 0)
                return heap ? heap[0] : nullptr;
            return local[0];
        }
    };

    uint8_t pad690[0x8A0 - 0x690];
    GrabSprings grabSprings;
    uint32_t grabbedObject; // handle of what the player holds with Activate (DestroyMouseSprings 40557 clears it)
    uint8_t pad8D4[0x8EC - 0x8D4];
    uint32_t sleepSeconds; // a Sleep/Wait Menu rest's remaining game seconds (WaitStep 40485 counts it down)
    NiNode* firstPerson3D; // CommonLibSSE PlayerCharacter::firstPerson3D (NiPointer), 1170's first-person model
    uint8_t pad8F8[0x92C - 0x8F8];
    uint32_t playerMapMarker; // handle of the marker placed on the map (40535 sets it, 40536 clears it)
    uint8_t pad930[0x938 - 0x930];
    uint32_t skillTrainingsThisLevel; // TrainingMenu::Train counts each training here
    uint8_t pad93C[0x9B8 - 0x93C];
    Skills** pSkills;
    uint8_t pad9C0[0x9D8 - 0x9C0];
    // CommonLib combatGroup: the player's own group, its targets every enemy it detects (41261 adds them)
    struct CombatGroup* combatGroup;
    uint8_t pad9E0[0xAC8 - 0x9D8];
    TESForm* locationForm;
    uint8_t padAC8[0x24];
    uint32_t grabMode; // 40552 and 42420. 1 for Activate and 2 for telekinesis.
    int32_t difficulty;
    uint32_t assumedIdentity;
    int8_t murder;
    uint8_t perkPoints; // CommonLib perkCount (Game.AddPerkPoints 55451)
    uint8_t flagsB0A; // saved, +0xB12 on 1.7.104; bit 4: hands bound (ActivateHandler), and ProcessTracking 38009 does not alternate slots
    uint8_t padB0B[0xB18 - 0xB0B];
    GameArray<TintMask*> baseTints;
    GameArray<TintMask*>* overlayTints;
    uint8_t padB38[0xBE2 - 0xB38];
    uint8_t playerFlags2; // 40586 stores SetAIDriven in bit 3
    // CommonLib PlayerFlags (0xBE0) byte 3; 0x20 isInCombat, set by UpdateInCombat (41238), read by IsInCombat (41024).
    uint8_t playerFlags3;
    uint8_t padBE4[0xBE8 - 0xBE4];

    [[nodiscard]] bool IsFlaggedInCombat() const noexcept { return playerFlags3 & 0x20; }
};

static_assert(offsetof(PlayerCharacter, perkRanks) == 0x4B8 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, journal) == 0x578 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, objectives) == 0x588 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, queuedTarget) == 0x648 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, grabMode) == 0xAFC + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, difficulty) == 0xB00 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, perkPoints) == 0xB09 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, flagsB0A) == 0xB0A + SkyrimRuntime::PlayerShift);
static_assert(sizeof(PlayerCharacter::PerkRank) == 0x10);
static_assert(sizeof(PlayerCharacter::GrabSprings) == 0x30);
static_assert(offsetof(PlayerCharacter, grabSprings) == 0x8A0 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, grabbedObject) == 0x8D0 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, sleepSeconds) == 0x8EC + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, firstPerson3D) == 0x8F0 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, playerMapMarker) == 0x92C + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, skillTrainingsThisLevel) == 0x938 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, pSkills) == 0x9B8 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, combatGroup) == 0x9D8 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, locationForm) == 0xAD0 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, baseTints) == 0xB18 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, overlayTints) == 0xB30 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, playerFlags2) == 0xBE2 + SkyrimRuntime::PlayerShift);
static_assert(offsetof(PlayerCharacter, playerFlags3) == 0xBE3 + SkyrimRuntime::PlayerShift);
static_assert(sizeof(PlayerCharacter) == 0xBE8 + SkyrimRuntime::PlayerShift);
