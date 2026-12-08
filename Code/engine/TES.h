#pragma once

#include <Forms/TESBoundObject.h>
#include <Primitives.h>
#include <ExtraData/ExtraContainerChanges.h>

struct NEW_REFR_DATA;
struct TESObjectCELL;
struct TESWorldSpace;
struct NiPoint3;
struct TESForm;
struct Actor;
struct BSTempEffect;
struct TESObjectREFR;
struct TESGlobal;
struct TESQuest;
struct EnchantmentItem;
struct IngredientItem;

struct GridCellArray
{
    virtual ~GridCellArray();

    virtual void UnloadAll();
    virtual void sub_02();
    virtual void SetCenter(int aX, int aY);
    virtual void ProcessDeltaChange(int aOffsetX, int aOffsetY);
    virtual void UnloadOffset(int aOffsetX, int aOffsetY);
    virtual void LoadOffset(int aOffsetX, int aOffsetY);
    virtual void MoveCell(int aFromX, int aFromY, int aToX, int aToY);
    virtual void SwapCells(int aFirstX, int aFirstY, int aSecondX, int aSecondY);

    uint32_t unk8{};
    uint32_t unkC{};
    uint32_t dimension{};
    TESObjectCELL** arr{};
};

static_assert(offsetof(GridCellArray, arr) == 0x18);

struct ImageSpaceModifierInstanceForm;

// An image-space modifier running (CommonLibSSE-NG ImageSpaceModifierInstance, an NiObject).
struct ImageSpaceModifierInstance
{
    // A form's (Papyrus ImageSpaceModifier.Apply), else none (its vfunc 0x27, IsForm).
    [[nodiscard]] ImageSpaceModifierInstanceForm* AsForm() noexcept
    {
        using TIsForm = ImageSpaceModifierInstanceForm*(ImageSpaceModifierInstance*);
        return reinterpret_cast<TIsForm**>(pVtable)[0x27](this);
    }

    void* pVtable;
};

struct ImageSpaceModifierInstanceForm : ImageSpaceModifierInstance
{
    uint8_t pad8[0x28 - 0x8];
    TESForm* pImod; // 28, TESImageSpaceModifier
};
static_assert(offsetof(ImageSpaceModifierInstanceForm, pImod) == 0x28);

struct TES
{
    static TES* Get() noexcept;

    // The cells loaded around the player: the interior, or the attached cells of the exterior grid.
    [[nodiscard]] std::vector<TESObjectCELL*> AttachedCells() const noexcept;

    uint8_t pad[0x78];
    GridCellArray* cells;

    uint8_t pad80[0xB0 - 0x80];
    int32_t centerGridX;
    int32_t centerGridY;
    int32_t currentGridX;
    int32_t currentGridY;
    TESObjectCELL* interiorCell;
    uint8_t padC8[0x108 - 0xC8];
    GameList<ImageSpaceModifierInstance> activeImageSpaceModifiers; // 108, NiPointer values
};

static_assert(offsetof(TES, cells) == 0x78);
static_assert(offsetof(TES, interiorCell) == 0xC0);
static_assert(offsetof(TES, activeImageSpaceModifiers) == 0x108);

struct ProcessLists
{
    static ProcessLists* Get() noexcept;

    // The effect shaders and art objects playing on the reference (sorted, unique form ids).
    std::vector<uint32_t> GetPlayingVisualFormIds(uint32_t aRefHandle) noexcept;
    // The magic effects (EffectSetting ids, sorted, unique) whose hit visuals play on the reference, whoever holds
    // them: a reanimate's play on its corpse (CommandEffect::GetVisualsTarget 34255), not on its caster.
    std::vector<uint32_t> GetDrawnEffectIds(uint32_t aRefHandle) noexcept;
    // Stops the effect shader / art object playing on the reference (Papyrus EffectShader.Stop,
    // VisualEffect.Stop).
    void StopEffectShader(TESObjectREFR* apRef, TESForm* apEffectShader) noexcept;
    void StopArtObject(TESObjectREFR* apRef, TESForm* apArtObject) noexcept;
    // ProcessLists::StopCombatAndAlarmOnActor (41340).
    void StopCombatAndAlarmOnActor(Actor* apActor, bool aNotAlarm) noexcept;
    // ProcessLists::RequestHighestDetectionLevelAgainstActor (41408): int32 in eax (40593 tests all of it; CommonLib
    // says int16); aSeeing counts who sees apActor.
    int32_t RequestHighestDetectionLevelAgainstActor(Actor* apActor, uint32_t& aSeeing) noexcept;
    // 41354: a crime of aType by apCriminal is on record (apVictim, apWitness null for any; aDay -1 any day).
    bool HasKnownCrime(TESObjectREFR* apVictim, TESObjectREFR* apCriminal, Actor* apWitness, uint32_t aType, int32_t aUnknown,
                       int32_t aDay) noexcept;

    uint8_t pad00[0x8];

    bool bProcessHigh;
    bool bProcessLow;
    bool bProcessMHigh;
    bool bProcessMLow;
    bool bProcessSchedule;
    uint8_t padD[0x3];
    int32_t numberHighActors;
    uint8_t pad14[0x30 - 0x14];
    GameArray<uint32_t> highActorHandleArray;
    GameArray<uint32_t> lowActorHandleArray;
    GameArray<uint32_t> middleHighActorHandleArray;
    GameArray<uint32_t> middleLowActorHandleArray;
    GameArray<uint32_t>* actorBuckets[4];
    uint8_t padB0[0x108 - 0xB0];
    GameArray<BSTempEffect*> magicEffects; // 108 - NiPointer<BSTempEffect>
    BSRecursiveLock magicEffectsLock;      // 120 - BSSpinLock
};

static_assert(offsetof(ProcessLists, highActorHandleArray) == 0x30);
static_assert(offsetof(ProcessLists, actorBuckets) == 0x90);
static_assert(offsetof(ProcessLists, magicEffects) == 0x108);
static_assert(offsetof(ProcessLists, magicEffectsLock) == 0x120);

struct Mod
{
    uint8_t pad0[0x58];
    char filename[104];
    uint8_t pad60[0x438 - 0xC0];
    uint32_t flags;
    uint8_t pad43C[0x478 - 0x43C];
    uint8_t standardId;
    uint8_t padStandardId;
    uint16_t liteId;

    [[nodiscard]] bool IsLoaded() const noexcept { return standardId != 0xFF; }

    [[nodiscard]] bool IsLite() const noexcept { return ((flags >> 9) & 1) != 0; }

    [[nodiscard]] uint16_t GetId() const noexcept { return IsLite() ? liteId : standardId; }

    [[nodiscard]] uint32_t GetFormId(uint32_t aBaseId) const noexcept;
};

static_assert(offsetof(Mod, filename) == 0x58);
static_assert(offsetof(Mod, standardId) == 0x478);
static_assert(offsetof(Mod, liteId) == 0x47A);

struct ModManager
{
    static ModManager* Get() noexcept;

    uint32_t Spawn(NiPoint3& aPosition, NiPoint3& aRotation, TESObjectCELL* apParentCell, TESWorldSpace* apWorldSpace, Actor* apCharacter) noexcept;
    // A new reference of apBase there (CreateReferenceAtLocation 13723), its handle; no watcher hears of it.
    uint32_t CreateReference(TESBoundObject* apBase, const NiPoint3& acPosition, const NiPoint3& acRotation, TESObjectCELL* apCell,
                             TESWorldSpace* apWorldSpace) noexcept;
    // The same, as PlaceAtMe places a base that is no leveled list (22511): the watcher below hears of it.
    uint32_t Place(TESBoundObject* apBase, const NiPoint3& acPosition, const NiPoint3& acRotation, TESObjectCELL* apCell,
                   TESWorldSpace* apWorldSpace) noexcept;
    // Told the form id of each reference the game creates (13723: PlaceAtMe, drops, quests', ash piles), on the
    // engine's threads; none while a save loads. One watcher; null stops.
    static void WatchCreated(void (*apWatcher)(uint32_t aFormId)) noexcept;
    // On this thread an explosion places its own object (Explosion::Initialize 43830): each game's explosion does.
    [[nodiscard]] static bool ExplosionPlaces() noexcept;
    Mod* GetByName(const char* acpName) const noexcept;

    // TESDataHandler::formArrays: GLOB 0x09, ENCH 0x15, INGR 0x1E, QUST 0x4D (CommonLibSSE-NG).
    uint8_t pad0[0xE8];
    GameArray<TESGlobal*> globals;
    uint8_t pad100[0x208 - 0x100];
    GameArray<EnchantmentItem*> enchantments;
    uint8_t pad220[0x2E0 - 0x220];
    GameArray<IngredientItem*> ingredients;
    uint8_t pad2F8[0x748 - 0x2F8];
    GameArray<TESQuest*> quests;
    uint8_t pad760[0xD60 - 0x760];
    GameList<Mod> mods;
    uint8_t padD70[0xDB8 - 0xD70];
    // Barter's stock (merchantInventory): made once, emptied (16136) and merged again (13770) at each barter fill; its
    // lists alias the merchant's and its chests' (read in IDA 1.7.104; CommonLibSSE-NG has one offset for both runtimes).
    ExtraContainerChanges::Data* merchantInventory;
};

static_assert(offsetof(ModManager, globals) == 0xE8);
static_assert(offsetof(ModManager, enchantments) == 0x208);
static_assert(offsetof(ModManager, ingredients) == 0x2E0);
static_assert(offsetof(ModManager, quests) == 0x748);
static_assert(offsetof(ModManager, mods) == 0xD60);
static_assert(offsetof(ModManager, merchantInventory) == 0xDB8);

struct Setting
{
    void* unk0;
    uint64_t data; // a string setting's: its text (const char*)
    const char* name;
};
static_assert(sizeof(Setting) == 0x18);
static_assert(offsetof(Setting, name) == 0x10);

struct INISettingCollection
{
    static INISettingCollection* Get() noexcept;

    struct Entry
    {
        Setting* setting;
        Entry* next;
    };

    Setting* GetSetting(const char* acpName) noexcept;

    uint8_t unk0[0x118];
    Entry head;
};
