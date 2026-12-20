#pragma once

#include <Primitives.h>
#include <Misc/BSString.h>
#include <Components/TESFullName.h>
#include <Forms/BGSStoryManagerTree.h>
#include <Forms/BGSBaseAlias.h>
#include <TESObjectREFR.h>

struct BGSLocation;
struct QuestStageItem;
struct TESGlobal;

struct BGSScene : TESForm
{
    GameArray<void*> phases;
    GameArray<uint32_t> actorIds;
};

struct TESQuest : BGSStoryManagerTreeForm
{
    enum class State : uint8_t
    {
        WaitingPromotion,
        Running,
        Stopped,
        WaitingForStage
    };

    enum Flags : uint16_t
    {
        StopStart = USHRT_MAX,
        None = 0,
        Enabled = 1 << 0,
        Completed = 1 << 1,
        AddIdleToHello = 1 << 2,
        AllowRepeatStages = 1 << 3,
        StartsEnabled = 1 << 4,
        DisplayedInHUD = 1 << 5,
        Failed = 1 << 6,
        StageWait = 1 << 7,
        RunOnce = 1 << 8,
        ExcludeFromExport = 1 << 9,
        WarnOnAliasFillFailure = 1 << 10,
        Active = 1 << 11,
        RepeatsConditions = 1 << 12,
        KeepInstance = 1 << 13,
        WantDormant = 1 << 14,
        HasDialogueData = 1 << 15
    };

    enum class Type : uint8_t
    {
        None = 0,
        MainQuest = 1,
        MagesGuild = 2,
        ThievesGuild = 3,
        DarkBrotherhood = 4,
        CompanionsQuest = 5,
        Miscellaneous = 6,
        Daedric = 7,
        SideQuest = 8,
        CivilWar = 9,
        DLC01_Vampire = 10,
        DLC02_Dragonborn = 11
    };

    // BGSQuestObjective (CommonLibSSE-NG).
    struct Objective
    {
        BSFixedString nameRef; // 0x0000
        TESQuest* parent;      // 0x0008
        char pad10[12];        // 0x0010
        uint16_t index;        // 0x001C
        uint8_t pad1E;
        uint8_t state; // 0x001F: 0 hidden, 1 displayed, 2/3 completed, 4/5 failed

        // As Papyrus' SetObjectiveDisplayed/Completed/Failed (56681-56683) set it (23933): the change, the HUD's messages.
        void SetState(uint8_t aState) noexcept;
    };

    static_assert(offsetof(Objective, parent) == 0x8);
    static_assert(offsetof(Objective, index) == 0x1C);
    static_assert(offsetof(Objective, state) == 0x1F);

    struct Stage
    {
        uint16_t stageIndex;
        uint8_t flags; // 1: done (TESQuest::LoadGame 25030 sets only this)

        uint8_t pad03[5];
        GameList<QuestStageItem> items;

        [[nodiscard]] bool IsDone() const noexcept { return flags & 1; }
        void SetDone(bool aDone) noexcept { flags = aDone ? (flags | 1) : (flags & ~1); }
    };

    static_assert(offsetof(Stage, items) == 0x8);

    // TESForm change flags of a quest (CommonLibSSE-NG TESQuest::ChangeFlags).
    enum ChangeFlags : uint32_t
    {
        kChangeQuestFlags = 1 << 1,
        kChangeObjectives = 1 << 29,
        kChangeStages = 1u << 31,
    };

    // The words of one start (BGSQuestInstanceText, made by 25098): <Alias=...> and <Global=...> read it by its id.
    struct Instance
    {
        struct Name
        {
            uint32_t alias, form;
        };
        struct Count
        {
            TESGlobal* global;
            float value;
            uint32_t pad0C;
        };
        uint32_t id;
        uint32_t pad04;
        GameArray<Name> names;   // 0x08
        GameArray<Count> counts; // 0x20
        uint16_t journalStage;   // 0x38
        uint8_t journalItem;     // 0x3A
    };

    TESFullName fullName;
    GameArray<Instance*> instanceData;
    uint32_t currentInstanceID;
    GameArray<BGSBaseAlias*> aliases; // 0x0058
    char pad70[0xD8 - 0x70];
    float questDelay;     // 0x00D8
    uint16_t flags;       // 0x00DC default init: 256
    uint8_t priority;     // 0x00DE
    Type type;            // 0x00DF
    uint32_t startEvent;  // 0x00E0 ENAM as CommonLibSSE-NG's QuestEvent index (8 REMP, the player's drop; read live), -1 none
    uint32_t padE4;
    GameList<Stage> stages;
    /*
    GameList<Stage>* pExecutedStages;  // 0x00E8
    GameList<Stage>* pWaitingStages;   // 0x00F0
    */
    GameList<Objective> objectives; // 0x00F8
    char pad108[0x100];             // 0x0108
    GameArray<BGSScene*> scenes;    // 0x0208
    char pad210[8];                 // 0x0210
    uint16_t currentStage;          // 0x0228
    bool alreadyRun;                // 0x022A
    char pad22B[2];
    BSString idName; // < this is the proper quest ID
    void* pStartEventData;
    uint64_t unkFlags;
    char pad250[24];

    TESObjectREFR* GetAliasedRef(uint32_t aAliasID) noexcept;
    // The reference alias with that id (25042); none for a location alias.
    BGSBaseAlias* GetRefAlias(uint32_t aAliasId) noexcept;
    // ReferenceAlias.ForceRefTo (25052, CommonLibSSE-NG ForceRefIntoAlias): fills it, gives the reference the alias's data.
    void ForceRefIntoAlias(uint32_t aAliasId, TESObjectREFR* apRef) noexcept;
    // The alias with that id, any kind.
    BGSBaseAlias* GetAlias(uint32_t aAliasId) noexcept;
    // A location alias's fill (LocationAlias.GetLocation: 25067, the quest's location fills under its alias lock).
    BGSLocation* GetAliasedLocation(uint32_t aAliasId) noexcept;

    Stage* GetStage(uint16_t aIndex) noexcept;
    [[nodiscard]] Instance* GetInstance(uint32_t aId) const noexcept; // As 25074.
    // A new start's words, filled from this game's aliases and globals (25098). The id goes up by one.
    void AddInstance() noexcept;

    // Sets or clears Completed (24991): the change, the QuestStatus event, the HUD's message.
    void SetCompleted(bool aCompleted);
    // Sets or clears Failed (24988): the change, the HUD's message.
    void SetFailed(bool aFailed) noexcept;
    // Its topics' lines read from the plugins, as its start does (25086, from QueuedPromoteQuestTask): a quest not
    // started with the game has no lines (TESTopicInfo forms) until then. A topic's loaded ones are kept.
    void LoadDialogue() noexcept;

    [[nodiscard]] bool IsStopped() const { return (flags & (Flags::Enabled | Flags::StageWait)) == 0; } // & 0x81

    bool SetStage(uint16_t stage);
};

// 25252 walks a stage's list. 25260 reads these fields on the selected journal item.
struct QuestStageItem
{
    uint8_t pad00[0x15];
    uint8_t index;
    bool journal;
    uint8_t pad17;
    TESQuest* quest;
    TESQuest::Stage* stage;
};
static_assert(offsetof(QuestStageItem, index) == 0x15);
static_assert(offsetof(QuestStageItem, journal) == 0x16);
static_assert(offsetof(QuestStageItem, quest) == 0x18);
static_assert(offsetof(QuestStageItem, stage) == 0x20);

// ObjectiveState::Event (CommonLibSSE-NG): raised before SetState writes.
struct ObjectiveEvent
{
    TESQuest::Objective* objective;
    uint32_t oldState;
    uint32_t newState;
};
static_assert(sizeof(ObjectiveEvent) == 0x10 && offsetof(ObjectiveEvent, newState) == 0xC);

static_assert(sizeof(TESQuest) == 0x268);
static_assert(offsetof(TESQuest, fullName) == 0x28);
static_assert(offsetof(TESQuest, instanceData) == 0x38);
static_assert(offsetof(TESQuest::Instance, names) == 0x8 && offsetof(TESQuest::Instance, counts) == 0x20);
static_assert(offsetof(TESQuest::Instance, journalStage) == 0x38 && sizeof(TESQuest::Instance) == 0x40);
static_assert(sizeof(TESQuest::Instance::Name) == 0x8 && sizeof(TESQuest::Instance::Count) == 0x10);
static_assert(offsetof(TESQuest, currentInstanceID) == 0x50);
static_assert(offsetof(TESQuest, aliases) == 0x58);
static_assert(offsetof(TESQuest, flags) == 0xDC);
static_assert(offsetof(TESQuest, startEvent) == 0xE0);
static_assert(offsetof(TESQuest, stages) == 0xE8);
static_assert(offsetof(TESQuest, objectives) == 0xF8);
static_assert(offsetof(TESQuest, currentStage) == 0x228);
static_assert(offsetof(TESQuest, unkFlags) == 0x248);
