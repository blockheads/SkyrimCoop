#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Every difference between the two Steam runtimes this build can target (docs/re/systems/runtime-versions.md).
namespace SkyrimRuntime
{
#if COOP_SKYRIM_1_6_1170
inline constexpr std::array<int, 4> Version{1, 6, 1170, 0};
inline constexpr std::string_view Name = "1.6.1170.0";
inline constexpr size_t PlayerShift = 0;
inline constexpr size_t VmShift = 0;
inline constexpr ptrdiff_t BookModeCall = 0x6F;      // BookMenu::ProcessMessage 51049's call of 35406
inline constexpr ptrdiff_t SwingImpulseCall = 0x6A6; // 38628's applyPointImpulse call
inline constexpr uint32_t WerewolfAvailablePerks = 320; // default object; vampire's follows (52538)
inline constexpr size_t LockpickShift = 0;              // LockpickingMenu fields from built3D (+0x108) on
#else
inline constexpr std::array<int, 4> Version{1, 7, 104, 0};
inline constexpr std::string_view Name = "1.7.104.0";
inline constexpr size_t PlayerShift = 0x8;
inline constexpr size_t VmShift = 0x10;
inline constexpr ptrdiff_t BookModeCall = 0x71;
inline constexpr ptrdiff_t SwingImpulseCall = 0x6BE;
inline constexpr uint32_t WerewolfAvailablePerks = 326; // six default objects inserted at 188 and 263
inline constexpr size_t LockpickShift = 0x14;
#endif

inline constexpr uint32_t SleepWaitOk = Version == std::array{1, 7, 104, 0} ? 524025 : 52488;
// MagicCaster::FireProjectile (34452), the pointer load before its first projectile access.
inline constexpr ptrdiff_t FiredProjectile = Version == std::array{1, 7, 104, 0} ? 0x374 : 0;

// ActiveEffect (34100) asks its value modifier how much of the effect took hold.
inline constexpr ptrdiff_t EffectSkillScale = Version == std::array{1, 7, 104, 0} ? 0x160 : 0;

// Direct calls to Actor::ApplySpell selected by hit perk entries 51 and 52.
inline constexpr ptrdiff_t WeaponHitSpell = Version == std::array{1, 7, 104, 0} ? 0x73 : 0;
inline constexpr ptrdiff_t BashHitSpell = Version == std::array{1, 7, 104, 0} ? 0x517 : 0;
inline constexpr ptrdiff_t ArrowHitSpell = Version == std::array{1, 7, 104, 0} ? 0x312 : 0;

// Calls of the alias getters made by quest targets, text expansion and read-only condition functions.
// Leave native alias ownership, scene actors, packages, scripts and stale-alias cleanup on the saved maps.
struct AliasRead
{
    uint32_t id{};
    ptrdiff_t offset{};
    bool marker{};
};
inline constexpr bool QuestReaders = Version == std::array{1, 7, 104, 0};
inline constexpr AliasRead QuestReferences[]{
    {25284, 0x31, true}, {25285, 0x6C, true},
    {23884, 0x4C}, {21655, 0x46}, {21658, 0x82}, {21660, 0x82},
    {29924, 0x13F}, {29924, 0x352}, {29924, 0x3B4}};
inline constexpr AliasRead QuestLocations[]{
    {23884, 0x12C}, {21654, 0x3E}, {21656, 0x3E}, {21661, 0x3C}, {21665, 0x3D},
    {21666, 0x3D}, {21687, 0x35}, {21689, 0x35}, {21690, 0x3D}, {21691, 0x3D}};

// Return from ConsoleFunc::SaveGame's call to 35727. Zero leaves console saves synchronous.
inline constexpr ptrdiff_t ConsoleSaveReturn = Version == std::array{1, 7, 104, 0} ? 0xC9 : 0;

// Journal 52923 tail-jumps to New Save or overwrite. Both return to FxDelegate::Callback (82641).
inline constexpr ptrdiff_t JournalSaveReturn = Version == std::array{1, 7, 104, 0} ? 0x1AE : 0;
inline constexpr std::array<uint8_t, 3> JournalSaveCall{0xFF, 0x53, 0x08};

// Actor::Update asks whether the player sneaks, then tests this teammate's package.
inline constexpr ptrdiff_t TeammateSneakCall = Version == std::array{1, 7, 104, 0} ? 0x53F : 0;

// ActivatePickRef (40548) first checks perk choices (41003), then calls ActivateRef (19796).
inline constexpr ptrdiff_t PickChoiceCall = Version == std::array{1, 7, 104, 0} ? 0xE3 : 0;
inline constexpr ptrdiff_t PickActivateCall = Version == std::array{1, 7, 104, 0} ? 0x10D : 0;

// InitNonNPCAnimation (19757) poses the saved door or lid by calling SetOpenState (14287).
inline constexpr ptrdiff_t LoadOpenReturn = Version == std::array{1, 7, 104, 0} ? 0xDF : 0;
// Explosion (43830) places its child through CreateReferenceAtLocation (13723).
inline constexpr ptrdiff_t ExplosionPlacementReturn = Version == std::array{1, 7, 104, 0} ? 0x109 : 0;

// Return from PayFine (40659) calling PayGoldToContainer (37511).
inline constexpr ptrdiff_t FinePaymentReturn = Version == std::array{1, 7, 104, 0} ? 0x130 : 0;

// TrainingMenu::Train (52667) pays the trainer through 37511.
inline constexpr ptrdiff_t TrainingPaymentReturn = Version == std::array{1, 7, 104, 0} ? 0xC8 : 0;

// Return from ObjectReference.Delete (56154) calling QueuePostRenderCall (53955).
inline constexpr ptrdiff_t DeleteQueueReturn = Version == std::array{1, 7, 104, 0} ? 0x129 : 0;
// Map menu picks and the compass upload.
inline constexpr ptrdiff_t MapPickCall = Version == std::array{1, 7, 104, 0} ? 0x11C : 0; // 53114
inline constexpr ptrdiff_t MapClearCall = Version == std::array{1, 7, 104, 0} ? 0x51 : 0; // 53128
inline constexpr ptrdiff_t CompassCall = Version == std::array{1, 7, 104, 0} ? 0x128 : 0; // 51668

// Live menu call sites and expected targets, read on Steam 1.7.104 only.
inline constexpr bool PhysicsSites = Version == std::array{1, 7, 104, 0};
inline constexpr bool LiveMenusVerified = Version == std::array{1, 7, 104, 0};
inline constexpr ptrdiff_t MenuStackCall = 0x682; // 82082
inline constexpr uintptr_t MenuStackTarget = 0x116BA60;
inline constexpr ptrdiff_t FavoritesModeCall = 0xE; // 51538 calls 35406
inline constexpr ptrdiff_t StatsModeCall = 0x3F; // 52518 calls 35406
inline constexpr ptrdiff_t RaceModeCall = 0x6A0; // 52345 calls 35406 before LoadSliders
inline constexpr ptrdiff_t PlayerModelCall = 0x7A; // 36581 calls virtual Get3D
inline constexpr ptrdiff_t LocalMapFreezeCall = 0xC2; // 53112
inline constexpr uintptr_t LocalMapFreezeTarget = 0xCE3AB0;

// Crime, Steam 1.7.104. The event source is shared by the set, modify and clear operations.
inline constexpr bool CrimeSites = Version == std::array{1, 7, 104, 0};
inline constexpr uintptr_t CrimeGoldEvents = 0x76E8E0;
inline constexpr size_t SetCrimeGoldSlot = 0xB5;
inline constexpr uint32_t Trespassing = 0x1000u;
inline constexpr uint32_t AttackOnSight = 0x8000u;
inline constexpr ptrdiff_t ServeTimeSkillCall = 0x3E0; // relative to 40656
inline constexpr uintptr_t ServeTimeSkillTarget = 0x78E5A0;
inline constexpr uint32_t WarningLocation = 0xF0; // 37556
inline constexpr uint32_t WarningTarget = 0x13A;
inline constexpr uint32_t WarningFacing = 0x1CB; // 39673
inline constexpr uint32_t WarningTurn = 0x207;
inline constexpr uint32_t WarningHandle = 0x250;
inline constexpr uint32_t WarningSay = 0x29C;
inline constexpr uint32_t WarningAction = 0x2C8;

// Presentation patch sites, Steam 1.7.104. Recheck these when targeting another runtime.
inline constexpr size_t RendererWindowStyle = 0x175; // Renderer::Init (77226)
inline constexpr size_t KeyboardCooperativeFlags = 0x57; // keyboard initialization (68781)
inline constexpr ptrdiff_t RendererStopTimerCall = 9; // Renderer::End (77246)
inline constexpr size_t CursorPostDisplaySlot = 6; // CursorMenu vtable (215246)

// Steam 1.7.104 only. The detection comparisons use the same target register (R14).
inline constexpr bool DetectionSites = Version == std::array{1, 7, 104, 0};
inline constexpr ptrdiff_t BumpedReference = 0x38B; // 40447 resolves the bumped character through 19750
inline constexpr ptrdiff_t DetectionRange = 0x16F; // 37774, before the non-target reduction
inline constexpr ptrdiff_t DetectionRays = 0x28D; // 37768, before the single-ray fallback
inline constexpr ptrdiff_t DetectionLight = 0x211; // 37774 calls 39509
inline constexpr ptrdiff_t DetectionSneak = 0x421; // 37774 calls 27284 for its target
inline constexpr ptrdiff_t StrikeCombatTarget = 0x237; // 44016 calls 38571
inline constexpr ptrdiff_t StrikeDetection = 0x364; // 44016 calls 37764 at priority 3

inline constexpr ptrdiff_t HeadPlayer = 0x287; // 38009 compares the chosen handle to 403520
inline constexpr ptrdiff_t HeadDetection = 0x29F; // 38009 calls 37758
inline constexpr ptrdiff_t HeadSelection = 0x399; // 38009 calls 12331
inline constexpr ptrdiff_t HeadAmbient = 0x489; // 38009 calls 38012
inline constexpr ptrdiff_t HeadPath = 0x6F7; // 38009 calls 37851
inline constexpr ptrdiff_t GlanceController = 0x4B; // 37919 calls 39856
inline constexpr ptrdiff_t CloseGlance = 0x3EE; // 37919, player exception within 100 units

inline constexpr uint32_t PackedVersion = (Version[0] << 24) | (Version[1] << 16) | (Version[2] << 4) | Version[3];
}
