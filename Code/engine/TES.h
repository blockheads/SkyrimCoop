#pragma once

#include <Forms/TESBoundObject.h>
#include <Forms/TESImageSpaceModifier.h>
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
struct BGSReferenceEffect;
struct TESObjectBOOK;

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
    static constexpr float kNotStarted = -10001.f; // 18567 writes the clock on the first render.
    static constexpr uint32_t kSkipSave = 1;       // 35656
    static constexpr uint32_t kCrossFade = 2 | 4;  // 35657 restores the two cross-fade pointers.
    uint8_t pad8[0x14 - 0x8];
    float strength;
    uint8_t pad18[0x20 - 0x18];
    float started;
    uint32_t flags;
    TESImageSpaceModifier* pImod;
};
static_assert(offsetof(ImageSpaceModifierInstanceForm, strength) == 0x14);
static_assert(offsetof(ImageSpaceModifierInstanceForm, started) == 0x20);
static_assert(offsetof(ImageSpaceModifierInstanceForm, flags) == 0x24);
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
    // Game.ClearTempEffects: every temp effect in both lists ends (41398).
    void ClearTempEffects() noexcept;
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
    char filename[260];
    uint8_t pad15C[0x438 - 0x15C];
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

    Mod* GetByName(const char* acpName) const noexcept;

    // TESDataHandler::formArrays: GLOB 0x09, ENCH 0x15, BOOK 0x1B, INGR 0x1E, RFCT 0x39, QUST 0x4D (CommonLibSSE-NG).
    uint8_t pad0[0xE8];
    GameArray<TESGlobal*> globals;
    uint8_t pad100[0x208 - 0x100];
    GameArray<EnchantmentItem*> enchantments;
    uint8_t pad220[0x298 - 0x220];
    GameArray<TESObjectBOOK*> books;
    uint8_t pad2B0[0x2E0 - 0x2B0];
    GameArray<IngredientItem*> ingredients;
    uint8_t pad2F8[0x568 - 0x2F8];
    GameArray<BGSReferenceEffect*> visualEffects;
    uint8_t pad580[0x748 - 0x580];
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
static_assert(offsetof(ModManager, books) == 0x298);
static_assert(offsetof(ModManager, ingredients) == 0x2E0);
static_assert(offsetof(ModManager, visualEffects) == 0x568);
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
