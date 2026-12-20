#pragma once

#include <Components/BaseFormComponent.h>
#include <Misc/BSFixedString.h>

enum class FormType : uint8_t
{
    TextureSet = 7,
    Global = 9,
    Faction = 11,
    HeadPart = 12,
    Eyes = 13,
    Race = 14,
    Spell = 22, // SpellItem (SPEL)
    Scroll = 23,
    Activator = 24, // TESObjectACTI
    Armor = 26,
    Book = 27,
    Container = 28,
    Door = 29,
    Ingredient = 30,
    Light = 31,
    Misc = 32,
    Static = 34,
    MovableStatic = 36,
    Tree = 38,
    Flora = 39,
    Furniture = 40,
    Weapon = 41,
    Ammo = 42,
    Npc = 43,
    LeveledCharacter = 44,
    Key = 45,
    Alchemy = 46,
    Projectile = 50, // BGSProjectile (PROJ)
    Hazard = 51,     // BGSHazard (HAZD), the base of a placed PHZD
    SoulGem = 52,
    LeveledItem = 53,
    Cell = 60,
    Reference = 61,
    Character = 62,
    PlacedHazard = 70,  // a hazard in the world (Hazard)
    WorldSpace = 71,
    TopicInfo = 76, // INFO
    Quest = 77,
    QuestItem = Quest,
    EffectShader = 85,
    Explosion = 87, // EXPL
    ImageAdapter = 90, // IMAD
    FormList = 91,     // FLST
    Message = 105,     // CommonLibSSE-NG FormType::Message (MESG, 0x69)
    MusicType = 109,   // MUSC
    WordOfPower = 118, // CommonLibSSE-NG FormType::WordOfPower (WOOP)
    Shout = 119,
    Scene = 122, // SCEN
    ArtObject = 125,
    Color = 133, // CLFM BGSColorForm (0x85), the factory 133 in 1.7.104
    Count = 0x87
};

struct BGSSaveFormBuffer;
struct BGSLoadFormBuffer;

// A plugin file (CommonLibSSE-NG TESFile): only its name.
struct TESFile
{
    uint8_t unk0[0x58];
    char fileName[260]; // 58
};
static_assert(offsetof(TESFile, fileName) == 0x58);

// The plugins a form comes from (CommonLibSSE-NG TESFileArray): the first defines it (TESForm::GetFile 14621 with 0).
struct TESFileArray
{
    TESFile** files; // 0
    uint32_t count;  // 8
};
static_assert(offsetof(TESFileArray, count) == 0x8);

struct TESForm : BaseFormComponent
{
    // A change record's entry (35503): its flags, and the buffer its changes went to when it unloaded or was
    // demoted (StoreChangesOnUnload 35570), its live flags then cleared.
    struct ChangeFlags
    {
        uint32_t flags{};
        uint64_t storedBuffer{};
        uint32_t unkC{};
    };

    enum FormFlags : uint32_t
    {
        DELETED = 1 << 0x5,
        PERSISTENT = 1 << 0xA, // TESForm::IsPersistent (19593): a reference the engine keeps when its cell unloads
        DISABLED = 1 << 0xB,
        UNLOCKED = 1 << 0x10, // a word of power's (14640; Game.IsWordUnlocked 55502 reads it)
        IGNORE_FRIENDLY_HITS = 1 << 0x14,
        STILL_LOADING = 1 << 0x15,
    };

    static TESForm* GetById(uint32_t aId);

    virtual void sub_4();
    virtual void sub_5();
    virtual void sub_6();
    virtual void sub_7();
    virtual void sub_8();
    virtual void sub_9();
    virtual bool MarkChanged(uint32_t aChangeFlag);
    virtual bool UnsetChanged(uint32_t aChangeFlag);
    virtual void sub_C();
    virtual void sub_D();
    virtual void Save(BGSSaveFormBuffer* apBuffer) const noexcept;
    virtual void Load(BGSLoadFormBuffer* apBuffer);
    virtual void InitLoadGame(BGSLoadFormBuffer* apBuffer);   // 0x10 (CommonLibSSE-NG)
    virtual void FinishLoadGame(BGSLoadFormBuffer* apBuffer); // 0x11
    virtual void sub_12();
    virtual void InitializeComponents(); // Called after Load
    virtual void sub_14();
    virtual FormType GetFormType();
    virtual void sub_16();
    virtual void sub_17();
    virtual void sub_18();
    virtual void sub_19();
    virtual void sub_1A();
    virtual void sub_1B();
    virtual void sub_1C();
    virtual void sub_1D();
    virtual void sub_1E();
    virtual void sub_1F();
    virtual void sub_20();
    virtual void sub_21();
    virtual void sub_22();
    // 14636 (TESObjectREFR's 19565): the deleted flag, recorded as form flags (AddChange 1); returns the old one.
    virtual bool SetDelete(bool aSet);
    virtual void sub_24();
    virtual void sub_25();
    virtual void sub_26();
    virtual void sub_27();
    virtual void sub_28();
    virtual void sub_29();
    virtual void sub_2A();
    virtual void sub_2B();
    virtual void sub_2C();
    virtual void sub_2D();
    // Actual function name is `GetTextForParsedSubTag`; passing an empty tag gets the full name of this form
    [[nodiscard]] virtual const char* GetName(const BSFixedString& acTag = {}) const noexcept;
    virtual void CopyFrom(TESForm* apForm);
    virtual void sub_30();
    virtual void sub_31();
    virtual const char* GetFormEditorID();
    virtual void sub_33();
    virtual void sub_34();
    virtual void sub_35();
    virtual void sub_36();
    virtual void ActivateReference();
    virtual void sub_38();
    virtual void unk_39();
    virtual void unk_3A();

    // void CopyFromEx(TESForm* rhs);
    [[nodiscard]] uint32_t GetChangeFlags() const noexcept;
    // Its changes sit in a stored buffer (StoreChangesOnUnload): kept, though no live flag shows them.
    [[nodiscard]] bool HasStoredChanges() const noexcept;

    [[nodiscard]] bool GetIgnoreFriendlyHit() const noexcept { return (formFlags & IGNORE_FRIENDLY_HITS) != 0; }
    void SetIgnoreFriendlyHit(bool aSet) noexcept
    {
        if (aSet)
            formFlags |= IGNORE_FRIENDLY_HITS;
        else
            formFlags &= ~IGNORE_FRIENDLY_HITS;
    }

    [[nodiscard]] bool IsStillLoading() const noexcept { return (formFlags & STILL_LOADING) != 0; }
    [[nodiscard]] bool IsDisabled() const noexcept { return (formFlags & DISABLED) != 0; }
    [[nodiscard]] bool IsDeleted() const noexcept { return (formFlags & DELETED) != 0; }
    [[nodiscard]] bool IsPersistent() const noexcept { return (formFlags & PERSISTENT) != 0; }
    void SetPersistent() noexcept { formFlags |= PERSISTENT; }
    [[nodiscard]] bool IsTemporary() const noexcept { return formID >= 0xFF000000; }
    [[nodiscard]] bool IsConsumable() const noexcept { return formType == FormType::Ingredient || formType == FormType::Alchemy; }

    // The plugin that defines it (14621 with 0), null for a form made at run time.
    [[nodiscard]] const TESFile* GetDefiningFile() const noexcept
    {
        return sourceFiles && sourceFiles->count ? sourceFiles->files[0] : nullptr;
    }

    TESFileArray* sourceFiles; // 08 (TESFileContainer)
    uint32_t formFlags;           // 10
    uint32_t formID;          // 14
    uint16_t inGameFormFlags; // 18 (CommonLibSSE-NG InGameFormFlag)
    FormType formType;
    uint8_t padForm;
};

static_assert(sizeof(TESForm) == 0x20);
static_assert(offsetof(TESForm, sourceFiles) == 0x08);
static_assert(offsetof(TESForm, formFlags) == 0x10);
static_assert(offsetof(TESForm, formID) == 0x14);
static_assert(offsetof(TESForm, inGameFormFlags) == 0x18);
static_assert(offsetof(TESForm, formType) == 0x1A);
