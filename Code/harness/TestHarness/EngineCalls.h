#pragma once

#include <array>

#include <functional>

#include <Havok/Raycast.h>
#include <Havok/SwingCast.h>
#include <TestHarness/FrozenActors.h>

#include <Diagnostics/EngineReads.h>
#include <Structs/Inventory.h>
#include <Structs/ScriptValue.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct BShkbAnimationGraph;
struct InputEventSource;

// The test harness's own engine calls (scripts/coop_test.py drives them through the harness's commands):
// staging, the player's input, and engine state the scenarios check. Test-only: the client's services
// go through the bridges, never through these.
namespace TestHarness::EngineCalls
{
struct CombatCandidateRead
{
    uint32_t FormId{};
    int32_t Detection{};
    uint16_t Attackers{};
    uint16_t Flags{};
    float Stealth{};
    bool LineOfSight{};
    bool ClearPath{};
    bool Invisible{};
    bool Sneaking{};
    float RawLight{};   // the target's process light (MiddleHighProcess+0x3A8, set by 0x140726250)
    float Light{};      // Actor::GetLightLevel 37775: what detection's light term starts from
};
struct CombatRead
{
    uint32_t ControllerTarget{};
    uint32_t ActorTarget{};
    uint32_t PapyrusTarget{};
    uint8_t State{};
    std::vector<CombatCandidateRead> Candidates;
    std::vector<std::string> Behavior; // each running thread's tree nodes, root first
    bool Fleeing{};
    bool Detected{};
    bool TargetLost{};
    bool Inactive{};
    bool Ignoring{};
    bool Stopped{};
    float LowMovementDelta{};
    uint32_t Unreachable{};
    uint32_t Areas{};
    std::array<float, 3> TargetPosition{};
    std::array<float, 3> TargetPredicted{}; // Character 47309, what the out-of-range check reads
    float CloseRange{};      // the out-of-range radius is CloseRange + Margin
    float Margin{};          // 50643
    float MarginMax{};
    float Reach{};
    float TargetReach{};     // 47336
    float SinceAttacked{};
    uint32_t TargetPathState{};  // the target's path follower: 90724 answers from a path in 1-8 and 13
    uint32_t TargetPathPoints{};
};
std::optional<CombatRead> ReadCombat(uint32_t aActorId);

// One detector's line of sight to a target (stealth.md, "Line of sight"): the engine's verdicts (37768, 37774) and
// probes, not its own rays: 37770 to each of torso, head and feet (37771), its collector taking the detector's layer.
struct SightRay
{
    uint32_t Location{};              // ACTOR_LOS_LOCATION: 3 torso, 2 head, 4 feet
    std::array<float, 3> To{};
    std::array<float, 3> HitAt{};
    bool Hit{};                       // 37770 hit some 3D on the way
    uint32_t HitReference{};          // that 3D's reference (19750), 0 for none
    std::string HitNode;
    uint32_t CastLayer{};             // the same line cast on layer 41 past the detector: the collision's layer
    uint32_t CastReference{};
    bool Sees{};                      // what 37768 counts: nothing hit, or the target's own 3D
};
struct SightRead
{
    uint32_t CombatTarget{};          // the detector's +0x104: with the player, it gets three rays
    float Angle{};                    // 37773, degrees from the detector's facing
    float HalfCone{};                 // half of fDetectionViewCone
    float Distance{};
    uint32_t Los{};                   // CalculateLOS (37768): the first location seen, 0 none
    int32_t Level{};                  // CalculateDetection (37774)
    bool InView{};
    bool LineOfSight{};
    float Sound{}, Sight{}, Sneak{};  // its three terms (0x14041CD90)
    int32_t TargetNoise{};            // the target's action noise (Actor +0x11C), the sound term's input
    float TargetNoiseTimer{};
    std::vector<SightRay> Rays;
};
std::optional<SightRead> ReadSight(uint32_t aDetectorId, uint32_t aTargetId);

// The engine reads the player build uses too (bug reports).
using namespace Diagnostics::EngineReads;

uint8_t GetReplayPhase(uint32_t aFormId) noexcept;
struct PoseVisibility
{
    // Its 3D drawn this frame (not kNotVisible): only then does the engine pose its skeleton.
    bool Drawn;
    bool WasInFrustum; // stale for an actor ProcessTracking skips
    uint32_t CullingState;
    uint32_t LastSeen;
};
std::optional<PoseVisibility> GetPoseVisibility(uint32_t aFormId) noexcept;

struct ActorPoolReadout
{
    uint32_t Index;
    float Base;
    float Permanent;
    float Temporary;
    float Damage;
    float Current;
};
std::vector<ActorPoolReadout> ReadActorPools(uint32_t aFormId) noexcept;

// An actor's factions as the engine reads them: its base's list, then its reference's ExtraFactionChanges (rank -1:
// left that faction), where Actor::SetFactionRank (37677) writes for a created base's reference.
struct FactionReadout
{
    uint32_t Faction;
    int8_t Rank;
    bool Reference; // from ExtraFactionChanges, not the base's list
};
std::vector<FactionReadout> ReadFactions(uint32_t aFormId) noexcept;

struct ActorRuntime
{
    uint8_t LifeState{};
    uint32_t State1{}, State2{};
    uint32_t NativeScene{}, OwnerScene{}, EffectiveScene{};
    bool ExtraPackage{}, ExtraPackageData{}; // the package an interrupt one stored, and its data (non-null): a pair (39186)
    uint32_t Changes{}; // its change record's flags: what an unload or a save writes of it
    bool Persistent{}; // kept when its cell unloads; else its changes are saved then (StoreChangesOnUnload 35570)
};
std::optional<ActorRuntime> ReadActorRuntime(uint32_t aFormId) noexcept;

struct NpcTemplateInfo
{
    uint32_t Id;
    uint32_t Type;
    std::string Name;
    uint32_t Face;
    uint32_t Template;
};
struct NpcTemplates
{
    std::vector<NpcTemplateInfo> Forms;
    uint32_t Original = 0;
    uint32_t Selected = 0;
};
// The reference's leveled choices and the base NPC's template chain, without changing either.
NpcTemplates ReadNpcTemplates(uint32_t aFormId) noexcept;

// --- Console and menus ---

// SKSE's AddUITask (SKSETaskInterface), for console commands run where typed ones run.
void SetUITaskQueue(void (*apAddUITask)(void*)) noexcept;
// `coc <cell>` without the console (PlayerCharacter::CenterOnCell_Impl 40437, all the coc handler 22873 calls): a
// console line makes every condition print its result (tls+0x600), millions of lines in a pack's new game.
bool CenterOnCell(const char* acpEditorId) noexcept;
// Runs the line now, as the console does (Console::ExecuteCommand).
void ExecuteConsoleCommand(const char* acpLine) noexcept;
// Runs the line where SKYRIMCOOP_CONSOLE_PHASE says: "ui" where typed commands run (the UI's message
// processing), otherwise queued for this frame; a cell change with the game paused, as the open console does.
void RunConsoleCommand(const std::string& acLine) noexcept;
// Lifts the pauses of the lines queued last frame (they have run). Once a frame, before new commands.
void EndConsolePauses() noexcept;
// Shows or hides a menu through the UI message queue, as the game does (the console: "Console").
void SetMenuShown(const char* acpMenu, bool aShown) noexcept;
// The flags of one open menu, for live-menu regressions.
std::optional<uint32_t> GetMenuFlags(const char* acpMenu) noexcept;
// The open lockpicking menu's lock and pick 3D are built (51950), nullopt with no menu.
std::optional<bool> IsLockpickBuilt() noexcept;
std::optional<bool> IsFirstPersonModelHidden() noexcept;
std::optional<bool> IsLocalMapShown() noexcept;
std::optional<bool> IsLocalMapReady() noexcept;
// Removes it, as the map's "Remove It" does (40536).
void ClearPlayerMapMarker() noexcept;
// A number or boolean (1/0) in an open menu's movie ("_root.Menu_mc.bFadedIn"); none: no such menu or value.
std::optional<double> GetMenuVariable(const char* acpMenu, const char* acpPath) noexcept;
// A string there (StartMenu's strCurrentState); none: no such menu or string.
std::optional<std::string> GetMenuText(const char* acpMenu, const char* acpPath) noexcept;

// --- Quests ---

// A quest as the engine holds it now (TESQuest): what its change form in a save carries, read live.
struct QuestState
{
    uint16_t Flags;
    uint16_t CurrentStage;
    bool AlreadyRun;
    uint32_t StartEvent; // ENAM's code (TESQuest::startEvent)
    std::vector<std::pair<uint16_t, bool>> Stages;      // executed stages: index, done
    std::vector<std::pair<uint16_t, uint8_t>> Objectives; // index, state
    struct Alias
    {
        uint32_t Id;
        std::string Name;
        uint32_t Ref;  // the reference filling it (GetAliasedRef 25066), 0 for none or a location alias
        uint16_t FillType; // BGSBaseAlias::fillType
        uint32_t Base; // that reference's base form
        uint32_t Location; // a location alias's fill (25067), 0 for none or a reference alias
    };
    std::vector<Alias> Aliases;
};
std::optional<QuestState> GetQuestState(uint32_t aQuestId) noexcept;
// Forgets that a run-once quest ran (TESQuest::alreadyRun), so a scenario can start it again; false if no such quest.
bool AllowQuestRerun(uint32_t aQuestId) noexcept;
// Fills the quest's reference alias with the reference, read from its plugin first when it is not in memory (indoors:
// aParentId its cell; outdoors: its worldspace and grid cell); false if either is missing.
bool ForceQuestAlias(uint32_t aQuestId, uint32_t aAliasId, uint32_t aRefId, uint32_t aParentId, int16_t aGridX, int16_t aGridY) noexcept;
// Lets the owner's hold on a promoted reference go now (DemoteReference 15331): with its cell unloaded the reference
// stores its changes, aliases included, and is collected; false while another owner keeps it, none if either is missing.
std::optional<bool> DemoteReference(uint32_t aRefId, uint32_t aOwnerId) noexcept;

// --- Magic ---

// --- Form state (world-state sync) ---

// What a form would write to a save (FormState::Save): for aChangeFlags, or its recorded changes.
struct SavedForm
{
    uint32_t FormId;
    uint32_t ChangeFlags;
    std::string Data;
};
std::optional<SavedForm> SaveFormState(uint32_t aFormId, bool aBaseForm, std::optional<uint32_t> aChangeFlags) noexcept;
bool LoadFormState(uint32_t aFormId, uint32_t aChangeFlags, const std::string& acData) noexcept;

// --- Scripts ---

// The state a script on that form is in (Object::currentState; "" is the empty state), as the VM binds it
// (FindBoundObject, its vfunc 0x1C).
std::optional<std::string> GetScriptState(uint32_t aFormId, const char* acpScript) noexcept;
// Puts the script back in a state (Object::currentState, as GotoState leaves it, without its OnEndState and
// OnBeginState): a scenario's reset of a script that runs once per state.
bool SetScriptState(uint32_t aFormId, const char* acpScript, const char* acpState) noexcept;

// A script variable's value (an auto property's is "::<Name>_var"). Type is the VM's Variable::Type:
// 0 none, 1-5 object/string/int/float/bool; an object's is its form (0 for None or an object type's raw value).
struct ScriptValue
{
    uint64_t Type{};
    int32_t Int{};
    float Float{};
    bool Bool{};
    std::string String;
    uint32_t Form{};
};
std::optional<ScriptValue> GetScriptVariable(uint32_t aFormId, const char* acpScript, const char* acpVariable) noexcept;
// Sets an int, float or bool variable, keeping its type (a scenario's control of a script's flag).
bool SetScriptVariable(uint32_t aFormId, const char* acpScript, const char* acpVariable, double aValue) noexcept;
// Sets an object variable or property to a form (BSScript::Variable::SetForm).
bool SetScriptVariableForm(uint32_t aFormId, const char* acpScript, const char* acpVariable, uint32_t aValueFormId) noexcept;

// The VM's running stacks (allRunningStacks: running, waiting in a latent call like Utility.Wait, or queued),
// each as its frames' "Script.Function", innermost first. Read on the game thread outside the VM's update.
struct ScriptStack
{
    uint32_t Id{};
    std::vector<std::string> Frames;
    uint32_t State{};  // BSScript::Stack::State: 0 running, 3 waiting on a latent function, 4-6 on another stack
    uint32_t Freeze{}; // FreezeState
    std::vector<uint32_t> Holders; // per frame: the stack inside that frame's script object now (0: none), Object+0x18
};
std::vector<ScriptStack> GetRunningScripts() noexcept;

// A script class's global natives, each with whether it acts on this game's player (NativeReach), as the VM has
// them (ObjectTypeInfo's global functions); none for a class the VM has not loaded.
struct GlobalNative
{
    std::string Name;
    bool ReachesThisPlayer{};
};
std::optional<std::vector<GlobalNative>> GetGlobalNatives(const char* acpClass) noexcept;

// --- Inventories ---

// How many of that item the reference holds (TESObjectREFR::GetContainerCount); none for no container or item.
std::optional<int64_t> GetItemCount(uint32_t aObjectFormId, uint32_t aItemFormId) noexcept;
// Every item the reference's container lists or its changes hold, with its count (a leveled list's not rolled);
// none for no container.
std::optional<std::vector<std::pair<uint32_t, int32_t>>> GetContainerItems(uint32_t aObjectFormId) noexcept;
// The reference's items with extra data (an enchantment, tempering, a name...): a loose item's own (count and
// extra data, extra data or not), else each stack with extra data its container holds; none: no such reference.
std::optional<std::vector<Inventory::Entry>> GetItemStacks(uint32_t aObjectFormId) noexcept;
// The player (or the holder, an actor or container) gets the item with its extra data, as an enchanting table's or a
// forge's item (our hooks see it).
bool GiveItem(const Inventory::Entry& acItem, uint32_t aHolderFormId = 0) noexcept;
// The player drops that many of the item as the inventory's Drop does (PlayerCharacter::DropObject 40454): its first
// stack with extra data, or with aPlain one without; the loose item made, none when it made none.
std::optional<uint32_t> PlayerDrops(uint32_t aItemFormId, int32_t aCount, bool aPlain) noexcept;
// The player stores that many of the item in the container as the container menu's Store does (RemoveItem into it,
// kStoreInContainer), the same stack as PlayerDrops; no container (0): removed, as the console's RemoveItem; false for
// no such stack or container.
bool PlayerStores(uint32_t aItemFormId, int32_t aCount, uint32_t aContainerFormId, bool aPlain) noexcept;
// The player's stack of the item with extra data (as PlayerDrops) improved as the tables do, through their engine
// calls and so our hooks: tempered to aHealth (InventoryChanges 16145) when above 0, enchanted with aEnchantment and
// its charge (EnchantObject 16146) when given. False: no such stack or enchantment.
bool PlayerImproves(uint32_t aItemFormId, float aHealth, uint32_t aEnchantment, uint16_t aCharge) noexcept;
// Each of the holder's stacks of the item with an extra data list: its count and the types its list holds
// (BSExtraData::GetType), past the fields Inventory::Entry reads. None: no such holder or item.
std::optional<std::vector<std::pair<int32_t, std::vector<uint32_t>>>> GetStackExtraTypes(uint32_t aHolder, uint32_t aItem) noexcept;
// One item on a holder, every way it is counted: its base container's entries naming it or a leveled list (form,
// count), its changes entry (delta and each list's count and extra types), GetContainerCount (ContainerCount) and what
// TESObjectREFR::GetInventory lists for it. None: no such holder or item.
struct InventoryEntryRead
{
    std::vector<std::pair<uint32_t, int32_t>> Base;
    bool HasEntry{};
    int32_t Delta{};
    std::vector<std::pair<int32_t, std::vector<uint32_t>>> Lists;
    int32_t Count{};
    int32_t Listed{};
};
std::optional<InventoryEntryRead> GetInventoryEntry(uint32_t aHolder, uint32_t aItem) noexcept;
// Whether the reference is enabled (its disabled flag, TESForm 0x800); none: no such reference.
std::optional<bool> IsReferenceEnabled(uint32_t aFormId) noexcept;
// A destructible's state: its health (ExtraObjectHealth, -1 while undamaged), destroyed flag, whether its stage model
// stands in for its base's (ExtraModelSwap) and whether its 3D is loaded.
struct Destruction
{
    float Health = -1.f;
    bool Destroyed = false;
    bool StageModel = false;
    bool Has3D = false;
};
std::optional<Destruction> GetDestruction(uint32_t aFormId) noexcept;
// The main menu's scan of every save, as Continue runs it (52898 -> PopulateSaveList 35760): the save list and the
// Journal's character map then know every playthrough in the folder. The characters of the saves listed.
[[nodiscard]] std::vector<uint32_t> ScanAllSaves() noexcept;
// The engine's current character's modded flag (BGSSaveLoadManager currentCharacterModded, +0xD4).
[[nodiscard]] bool CurrentCharacterModded() noexcept;
// The engine's current character set to exactly {aId, aModded} (SetCurrentCharacter 35751): a pair read before, put back.
void RestoreCharacter(uint32_t aId, bool aModded) noexcept;
// This machine's own characters gone (JoinBridge's My Games/.../SkyrimCoop/characters), or only aId's: a player new
// to co-op.
void ForgetCharactersHere(uint64_t aId = 0) noexcept;

// --- Staging and the player's own input ---

// The player's buttons, by the user event they are mapped to.
enum class Button : uint8_t
{
    RightHand,  // "Right Attack/Block": swing, block, or charge and cast the right hand's spell
    LeftHand,   // "Left Attack/Block"
    ReadyWeapon, // "Ready Weapon": draw or sheathe
    Sneak,       // "Sneak": toggles sneaking (the default mapping)
    Forward,     // "Forward": walks or swims where the camera looks
    Shout,       // "Shout": the equipped shout or power
    Activate,    // "Activate": uses what the player looks at; held, grabs a physics object
    Back,        // "Back": walks backwards, still facing ahead
    StrafeLeft,  // "Strafe Left"
    StrafeRight  // "Strafe Right"
};
// Sends the button through the game's input dispatch, as its device would (docs/re/systems/input.md):
// down with aHeldSecs 0 is the press, down with aHeldSecs > 0 the event a device sends every frame while
// the button stays down, and up the release after aHeldSecs. Everything that listens to input sees it,
// the same as a player's. False if the input system is not up.
bool SendPlayerButton(Button aButton, bool aDown, float aHeldSecs) noexcept;
// A keyboard key by DirectInput scan code, as the keyboard sends it: given the user event the key is mapped
// to in the open menu or gameplay (ControlMap), then through the same dispatch.
bool SendKey(uint32_t aScanCode, bool aDown) noexcept;
// A typed character, as the keyboard sends it for text fields (a CharEvent through the same dispatch).
bool SendChar(uint32_t aCharacter) noexcept;
// BSInputDeviceManager::singleton (402776): the input events' source (BSTEventSource<InputEvent*>) at its start.
InputEventSource* GetInputDeviceManager() noexcept;
// A mouse button (0 left, 1 right) and a mouse move by a delta, the same way.
bool SendMouseButton(uint32_t aButton, bool aDown) noexcept;
bool SendMouseMove(int32_t aDeltaX, int32_t aDeltaY) noexcept;
// What the control map does with keys now (ControlMap): its input contexts (the top last), the controls
// on, and the two flags that make it map keyboard keys to nothing.
struct InputState
{
    std::vector<uint32_t> Contexts;
    uint32_t Controls{};
    int TextEntry{};
    bool IgnoreKeyboardMouse{};
};
std::optional<InputState> GetInputState() noexcept;
void ForcePlayerFirstPerson() noexcept;
// The player's camera to third person (PlayerCamera::ForceThirdPerson 50796).
void ForcePlayerThirdPerson() noexcept;
// Turns the player toward an actor, yaw and pitch, in first person (aimed spells fly where the camera
// looks).
bool FacePlayerToward(uint32_t aTargetFormId) noexcept;
// Moves the player aDistance from a reference (an actor, a trigger), on the line toward where the player stands (or
// the bearing's side), and faces it. A move, not a teleport: no cell arrival. The spot is checked with rays first:
// a floor under it (the player stands on it), headroom, room beside it, and nothing between it and the target; a blocked bearing
// tries others ever further round. The bearing used, or why none would do.
struct Placement
{
    bool Placed{};
    float Bearing{};     // degrees, 0 north, 90 east
    float Position[3]{}; // the player's feet
    std::string Blocked; // each bearing tried and what stopped it, when none would do
};
Placement PlacePlayerBefore(uint32_t aTargetFormId, float aDistance, std::optional<float> aBearingDegrees = std::nullopt) noexcept;
// Moves the player to that spot (its feet), facing the reference.
bool PlacePlayerAt(const float acPosition[3], uint32_t aTargetFormId) noexcept;
// A reference's first body woken, moving at that velocity (game units/s; 78089). False: no dynamic body.
bool SetBodyVelocity(uint32_t aFormId, const float acVelocity[3]) noexcept;

// A ray through the player's cell's physics world (bhkWorld::PickObject), as a collision layer sees it (30, the
// character controller's: what stops a player walking). Game units.
using RayHit = GameRaycast::RayHit;
// None: no physics world here, or the frame's picks are spent (bhkPickData::pickFailed; try the next frame). The
// player's own collision is passed through, and aThrough's (an actor the ray starts in).
std::optional<RayHit> CastRay(const float acFrom[3], const float acTo[3], uint32_t aLayer = 30, uint32_t aThrough = 0) noexcept;
// Unequips everything in this game only, nothing sent (a copy that drifted).
void UnequipAllUnsynced(uint32_t aFormId) noexcept;
// Unequips everything (Actor::UnEquipAll: worn stacks, the hands' spells, the voice), sent as its owner's changes.
// False: no such owner here with a process (a copy is strip's).
[[nodiscard]] bool UnequipAll(uint32_t aFormId) noexcept;
// Empties both hands (AIProcess::equippedObject): a spell through UnEquipSpell 38903, an item through UnequipObject
// 38901, each sent as its owner's change; worn armor stays. False as UnequipAll.
[[nodiscard]] bool LowerHands(uint32_t aFormId) noexcept;
// The engine's own reset of what the actor wears to its base's outfit (TESNPC::ResetWornToOutfit 418622, as a 3D load
// runs it: inventory-changes.md), through our hook: what it wears right after, before any service answers. None: no
// such actor or NPC base.
std::optional<std::vector<uint32_t>> ResetWornToOutfit(uint32_t aFormId) noexcept;
// DoReset3D(false) (40255) in this game only: its 3D rebuilt, possibly queued; whether its worn init (24725) runs is
// not checked. False: no such actor.
bool Reset3D(uint32_t aFormId) noexcept;
// As the game does them, through its own entry points, so our hooks see them as they see the game's
// (the bridge's Activate and lock replays call past the hooks): the player activates the object
// (pressing E on it), and the object's lock changes.
void PlayerActivates(uint32_t aObjectFormId) noexcept;
// The engine's path request from the player to a reference (Actor 37893): its id, -1 none built, -2 no reference.
int64_t PlayerPathRequest(uint32_t aTargetFormId, float aSpeed) noexcept;
// One end of a path on the navmesh: the point asked, the closest triangle (its NavMesh form id) and the point on it.
struct PathEnd
{
    bool resolved = false;
    uint32_t navMesh = 0;
    uint16_t triangle = 0xFFFF;
    std::array<float, 3> at{};
    std::array<float, 3> point{};
    uint16_t triangleFlags = 0;   // 0x1000: under a closed door (BSNavmesh::AddClosedDoor 91167)
    uint32_t closedDoor = 0;      // that door's reference, when the triangle is in the navmesh's closed doors
};
struct PathProbe
{
    bool found = false;    // the reference, in a cell
    bool searched = false;
    bool built = false;    // the engine's search found a path
    bool incomplete = false;
    uint32_t virtualNodes = 0;
    uint32_t nodes = 0;
    float pathLength = 0.f; // the search's path through its nodes, then on to the goal, units
    std::vector<std::array<float, 3>> path; // the search's loaded nodes, in order
    PathEnd start;
    PathEnd goal;
    // Both ends on one navmesh: whether its triangles join them (edges only, no other navmesh), the fewest
    // triangles between, the closed-door triangles on that way and the navmesh's obstacles.
    bool sameNavmesh = false;
    bool linked = false;
    uint32_t hops = 0;
    float wayLength = 0.f;        // along the joined way's triangle centres, units
    std::vector<std::array<float, 3>> way; // the joined way: edge midpoints and triangle centres, from the start
    uint32_t closedDoorsOnWay = 0;
    uint32_t ledgesOnWay = 0;     // jump links (up or down) the way crosses
    uint32_t portalsOnWay = 0;    // same-navmesh portals and switchable portals it crosses
    uint32_t goalPiece = 0;       // triangles the goal's triangle reaches by every link in its own navmesh
    uint32_t goalPieceExits = 0;  // links from that piece into other navmeshes
    // Doors on each piece's triangles (form ids; 0 a door without a reference), and which the search holds closed.
    std::vector<uint32_t> startDoors;
    std::vector<uint32_t> goalDoors;
    std::vector<uint32_t> closedDoors;
    uint32_t obstacles = 0;
    // Every reference the obstacle manager has cutting navmeshes, and whether it cuts the start's navmesh.
    struct Obstacle
    {
        uint32_t ref = 0;
        uint32_t base = 0;
        std::string name;     // the base form's name
        uint8_t kind = 0;     // the base form's type
        bool actor = false;
        bool onNavmesh = false;
        float distance = 0.f; // from the actor pathing
        std::array<float, 3> at{};
    };
    std::vector<Obstacle> obstacleRefs;
    // Unjoined ends: the nearest walkable step from the start's piece onto the goal's (triangle centres no steeper
    // than a ramp, ~22 degrees), and the way to it along the start's piece (shared edges' midpoints), for crossing by input.
    bool crossable = false;
    std::vector<std::array<float, 3>> crossingRoute; // ends at the start side's centre
    std::array<float, 3> crossingTo{};               // the goal side's centre
    float crossingGap = 0.f;
};
// Why PathToReference would refuse, without moving anyone: both ends resolved and the search run at once.
// From the player, or from another actor (0x14 the player) to compare an NPC's request.
PathProbe ProbePath(uint32_t aFromFormId, uint32_t aTargetFormId) noexcept;
// The player's capsule and the steepest ground it walks, from its character controller (game units, degrees).
struct PlayerCapsule
{
    bool found = false;
    float radius = 0.f;
    float height = 0.f;
    float actorHeight = 0.f;
    float scale = 0.f;
    float maxSlope = 0.f; // 0 when the controller is not a proxy one
};
PlayerCapsule ReadPlayerCapsule() noexcept;
// The obstacle manager's references (distance from the player; onNavmesh: cuts that navmesh).
std::vector<PathProbe::Obstacle> ReadObstacleRefs(uint32_t aMeshId) noexcept;
// A reference's base form, the base's name ("" none) and where it is, for readouts naming what they hit.
struct RefLabel
{
    bool found = false;
    uint32_t base = 0;
    std::string name;
    std::array<float, 3> at{};
};
RefLabel ReadRefLabel(uint32_t aRefFormId) noexcept;
// The navmesh under a spot drawn into a grid (cells of aCell units from aCorner, rows north to south): per cell the
// navmesh's height there and its piece (-1 none; numbered the player's first, the target's next, then the rest).
struct NavmeshCover
{
    uint32_t navMesh = 0;
    std::vector<float> z;
    std::vector<int32_t> piece;
    std::vector<uint32_t> pieceSizes;
    int playerPiece = -1;
    int targetPiece = -1;
};
NavmeshCover RasterNavmesh(const std::array<float, 3>& acAt, float aWest, float aNorth, float aCell, int aCols, int aRows,
                           uint32_t aTargetFormId) noexcept;
bool ChangeLockAsGame(uint32_t aObjectFormId, bool aLocked, uint8_t aLockLevel) noexcept;
// Freezes the actor in this game, as PapyrusExtender's FreezeActor does: out of furniture, no AI (kProcessMe), restrained (no
// movement), no velocity, and its controller neither pushed nor colliding with characters, so it stands still and
// players pass through it; it still takes hits. Thawing puts back what freezing changed.
bool FreezeActor(uint32_t aFormId, bool aFrozen) noexcept;
// Its saved freeze dropped, unthawed: the actor is gone.
void ForgetFrozen(uint32_t aFormId) noexcept;
// Alive, dead or dying (Actor::IsDead), or gone (no such actor, or deleted).
FrozenActors::Life ActorLife(uint32_t aFormId) noexcept;
// A copy takes its own do-nothing package, as when its owner's is one the engine made (SkyrimBridge::SetCopyAiFields).
bool CopyHoldsDoNothing(uint32_t aFormId) noexcept;
// The actor's running package into its extras, as an interrupt package starting stores it (39186); true with both
// ExtraPackage and data in ExtraPackageData.
bool StorePackageInExtra(uint32_t aFormId) noexcept;
// The owner holds the reference persistent, as a quest alias fills (PromoteReference 15330); DemoteReference lets go.
bool PromoteReference(uint32_t aRefId, uint32_t aOwnerId) noexcept;
// Probe: the rider on the mount at once, its own MountInteraction (Actor::PutOnMount), even with another rider on it.
bool PutOnMount(uint32_t aRiderId, uint32_t aMountId) noexcept;
// Probe: the engine's own get-on (InitiateMountPackage 37905, not our hook) onto a horse someone already rides.
bool BoardRiddenMount(uint32_t aRiderId, uint32_t aMountId) noexcept;
// Probe: PutOnMount, then seated (sit state 3) as the get-on clip's end leaves a rider, with no clip.
bool SeatOnMount(uint32_t aRiderId, uint32_t aMountId) noexcept;
// Probe: the engine's quick get-on (Actor::SitOnMountQuick), a ridden mount too.
bool SitOnMountQuick(uint32_t aRiderId, uint32_t aMountId) noexcept;
// Probe: the horse's slot set to this rider's own interaction (12074), as a new driver would need.
bool TakeReins(uint32_t aRiderId, uint32_t aMountId) noexcept;
// Probe: a graph event to the actor's graphs (TESObjectREFR::SendAnimationEvent); true when one took it.
bool SendGraphEvent(uint32_t aFormId, const std::string& acEvent) noexcept;
// The crosshair's prompt for this actor (TESNPC::GetActivateText 24716, our hook's answer too); empty for none, nothing
// when it is no actor with an NPC base here.
std::optional<std::string> GetActivateText(uint32_t aRefId) noexcept;
// A mount's kMountPointClear (flags2 bit 2, Actor::MOUNT_POINT_CLEAR); none for no such actor.
std::optional<bool> MountPointClear(uint32_t aActorId) noexcept;
// A reference's display name and its ExtraTextDisplayData (names.md): cached text, message, quest, instance.
struct NameData
{
    bool Found = false;
    std::string Name;
    bool HasText = false;
    std::string Cached;
    uint32_t Message = 0;
    uint32_t Quest = 0;
    int32_t Instance = 0;
    float Temper = 0.f;
    uint16_t CustomLength = 0;
    uintptr_t TextPointer = 0; // DisplayName.data: its pool entry starts 0x18 before (BSStringPool::LookupOrInsert)
    uint32_t EntryFlags = 0;   // the entry's +0x8: reference count in the low 15 bits
};
NameData GetNameData(uint32_t aRefId) noexcept;
// Probe: the actor's custom name set again, as a copy's name part does (ExtraDataList::SetCustomName).
bool SetCustomName(uint32_t aRefId, const std::string& acName) noexcept;
// Takes the actor out of any furniture and moves it to that spot in the player's cell, wherever it was (loaded or
// not), as MoveTo does (56626).
bool MoveActorToPlayer(uint32_t aFormId, const float acPosition[3]) noexcept;
// Takes the actor out of any furniture and back to where the game placed it (its editor location, 19516).
bool MoveActorHome(uint32_t aFormId) noexcept;
// Opens or closes the door in this game only, as ObjectReference.SetOpen does (snapped: no animation).
bool SetDoorOpen(uint32_t aObjectFormId, bool aOpen, bool aSnap) noexcept;

// --- Engine state the scenarios check ---

// The doors, containers and furniture in the player's cell, with where they stand.
struct CellObject
{
    uint32_t Id;
    float Position[3];
    uint32_t Base = 0;
    bool Activator = false;          // TESObjectACTI
    bool ActivatorFurniture = false; // a lever furniture (TESObjectREFR::IsActivatorFurniture)
};
std::vector<CellObject> GetCellObjects() noexcept;

// A reference in a loaded cell as this game holds and shows it: everything world-state sync could carry
// (scripts/coop_test.py's world diff compares the two games').
// A door's lock as each side holds it (the readout for "Doors the host's NPCs unlock"): its own ExtraLock, else its
// linked door's (GetLock 20223); AddLockChange 19512 records on the holder.
struct DoorLockState
{
    bool Exists{};
    bool OwnLock{};
    bool Locked{};
    uint8_t Level{};
    uint32_t Changes{};
    uint32_t Linked{};      // the load door's other side, 0 for none
    bool LinkedExists{};
    bool LinkedOwnLock{};
    bool LinkedLocked{};
    uint8_t LinkedLevel{};
    uint32_t LinkedChanges{};
};
DoorLockState GetDoorLock(uint32_t aRefId) noexcept;

struct ReferenceState
{
    uint32_t Id;
    uint32_t Base;
    uint8_t BaseType; // FormType
    bool Actor;
    uint32_t Cell;
    uint32_t Flags; // TESForm::flags: disabled 0x800, deleted 0x20, harvested 0x2000
    float Position[3];
    float Rotation[3];
    float Scale;
    bool Has3D;
    bool Hidden;            // its 3D's kHidden
    float Position3D[3];    // its 3D's world position (what the player sees)
    // The node its 3D hangs under and that node's index in its own parent: a cell's static (3) or dynamic (4)
    // branch; the engine updates only the dynamic one every frame (docs/re/systems/physics.md).
    std::string Branch;
    int32_t BranchIndex{-1};
    uint32_t Flags3D{}; // its 3D's NiAVObject flags (selective update bits among them)
    bool HasLock;
    bool Locked;
    uint8_t LockLevel;
    uint8_t OpenState;      // doors and containers (TESObjectREFR::OpenState)
    uint32_t Owner;         // ExtraOwnership, 0 none
    uint32_t Changes;       // its change record's flags: what this game keeps when its cell unloads
    std::optional<std::vector<std::pair<uint32_t, int32_t>>> Items; // not actors' (GetContainerItems)
    uint32_t Leveled{};
    bool Stored{};       // its changes in a stored buffer (TESForm::HasStoredChanges)                                              // its base container's leveled entries
    bool OnPath{};       // moved by a TranslateTo path on this game's clock (ExtraRefrPath, 18898)
    std::vector<std::string> Scripts; // of the classes asked for, those a script bound to it is or extends (104792)

    // With details: the side effects a change has on what the player sees and touches.
    struct Node
    {
        std::string Name;
        float Position[3];
        float Rotate[9]; // world rotation, row-major
        float LocalPosition[3];
        float LocalRotate[9];
    };
    std::vector<Node> Pose; // its 3D's named nodes: where any animation left them
    using Body = Diagnostics::EngineReads::RagdollBody;
    std::vector<Body> Collision;                      // its 3D's physics bodies
    std::vector<std::pair<std::string, uint32_t>> Graph; // its active behavior graph's variables, raw
    std::vector<uint32_t> Effects;                    // effect shaders and art objects playing on it
};
// Every reference in the loaded cells: the interior, or the attached exterior grid (TES). With aDetails, each
// one's pose, physics, graph and effects too (larger); acClasses: the script classes to look for on each.
std::vector<ReferenceState> GetLoadedReferences(bool aDetails, const std::vector<std::string>& acClasses = {}) noexcept;

// Every reference effect playing on the reference or aimed at it (a VisualEffect's facing target): what shows, and
// whether its art's model loaded, hangs in the scene and is hidden.
struct ReferenceEffectReadout
{
    bool Shader{};
    uint32_t Form{};      // the effect shader or art object
    uint32_t Target{};    // the reference it plays on
    uint32_t AimTarget{}; // the one it faces
    bool Finished{};
    bool AtCamera{};
    bool Attached{};
    bool Loaded{};   // the art's model
    bool InScene{};  // the model has a parent
    bool Hidden{};
    NiPoint3 Position{};
};
std::vector<ReferenceEffectReadout> GetReferenceEffects(uint32_t aFormId) noexcept;
// Sets the difficulty as the settings menu does (53310): iDifficulty, then PlayerCharacter::SetDifficulty (40563).
void ChooseDifficulty(uint32_t aDifficulty) noexcept;
// The actor is in a kill move, either half (Actor::IsInKillMove 38615).
bool IsInKillMove(uint32_t aFormId) noexcept;
// What decides a kill move for an attack (the ShouldAttackKill condition, 21744).
struct KillMoveCheck
{
    bool ShouldAttackKill; // Actor::sub_38559: a fatal hit, a killable victim, an attacker in combat
    bool Killable;         // Character::sub_37229(victim, attacker)
    bool EngagingInCombat; // Actor::EngagingInCombat (38563), the attacker
    bool InKillMove;       // Actor::IsInKillMove (38615), the attacker
    uint32_t CrosshairActor; // the actor under the player's crosshair (CrosshairPickData)
    uint32_t AttackTarget;   // whom an attack starting now targets (Actor::sub_47272 in reach, as PlayerControls 42350
                             // picks it)
    float AttackReach;       // Actor::GetAttackReach (38538): the current weapon's reach, unarmed without one
    float VictimGap;         // TESObjectREFR::sub_47273(attacker, victim): distance less both bodies, what 47272 compares
    uint32_t RightEntry;     // the middle process's right-hand entry (+0x260), what GetCurrentWeapon (39806) reads
    uint32_t RightObject;    // AIProcess::equippedObject[1] (+0xF8)
};
KillMoveCheck CheckKillMove(uint32_t aAttackerFormId, uint32_t aVictimFormId) noexcept;
// Each condition of an idle and its parents (TESIdleForm::parentIdle), evaluated alone as the engine does
// for the subject on the target: which one keeps an animation (a kill move) from being picked.
struct IdleCondition
{
    uint32_t Idle;
    uint16_t Function; // the condition function (CommonLib FUNCTION_DATA::FunctionID)
    uint8_t OpCode;    // TESConditionItem::OpCode: == != > >= < <=
    bool Or;           // grouped with the next item
    uint8_t RunOn;     // TESConditionItem::RunOn
    float Comparison;  // a global's value when it compares against one
    bool True;
};
std::vector<IdleCondition> CheckIdleConditions(uint32_t aIdleFormId, uint32_t aSubjectFormId,
                                               uint32_t aTargetFormId) noexcept;
// The idle and its parents up the idle tree: the behaviour event each sends (ENAM; empty on a branch) and
// whether its whole condition list holds for the subject on the target, as the engine groups it.
struct IdleNode
{
    uint32_t Idle;
    std::string Event;
    bool Passes;
};
std::vector<IdleNode> CheckIdleTree(uint32_t aIdleFormId, uint32_t aSubjectFormId, uint32_t aTargetFormId) noexcept;
// Puts the package in the actor's running slot and sends its package event, as package evaluation would
// (ActorPackage::InitFromPackage 38959, TESPackageEvent): staging on the owner, with the actor frozen so evaluation
// does not replace it.
bool PutPackage(uint32_t aFormId, uint32_t aPackageId) noexcept;
// AIProcess::processLevel (0 high, 1 middle-high, 2 middle-low, 3 low); none without a process.
std::optional<uint8_t> GetProcessLevel(uint32_t aFormId) noexcept;
// Where the game placed the reference (TESObjectREFR::GetEditorLocation 19514): its world or cell and position.
struct EditorHome
{
    uint32_t WorldOrCell{};
    float Position[3]{};
};
std::optional<EditorHome> GetEditorHome(uint32_t aFormId) noexcept;
// The reference's parent cell is attached here (cell state 7): its cell in this game's loaded grid.
bool IsParentCellAttached(uint32_t aFormId) noexcept;
// The condition GetIsCurrentPackage (21529) on the actor: what dialogue lines read.
std::optional<bool> IsCurrentPackage(uint32_t aFormId, uint32_t aPackageId) noexcept;
// The condition GetFactionRank (21493) on the actor: -1 when not a member, as conditions read it.
std::optional<int32_t> GetFactionRank(uint32_t aFormId, uint32_t aFactionId) noexcept;
// The actor's behaviour graph state as a spawn sends it (TESObjectREFR::SaveAnimationGraphState), and the
// microseconds the save took; empty without the actor or its graphs. Measuring graph replication.
std::string SaveGraphState(uint32_t aFormId, int64_t& aMicroseconds) noexcept;
// Loads a saved state into the actor now, as a spawn does (LoadAnimationGraphState); false if it failed.
bool LoadGraphState(uint32_t aFormId, const std::string& acState, int64_t& aMicroseconds) noexcept;
// The variables each of the actor's graphs writes itself (GraphVariableWriters), with the node writing it and
// the project-wide name of the node's index, to check how sub-behaviours index variables.
// A behaviour's state machine as this character's clone holds it, active or not.
struct GraphMachine
{
    std::string Behaviour;
    std::string Name;
    bool Active = false;
    std::string State;         // the current state's name
    std::string StartOverride; // the state the next activation enters (59405), empty for none
    uintptr_t Clone = 0;
    bool TemplateActive = false;
    std::string TemplateState;
    std::string TemplateStart; // the start state every new clone copies (59330)
};
// Every state machine clone in the actor's graphs (each behaviour's template-to-clone map, 58359), those whose name
// holds `acFilter`: what an inactive machine will resume or start in.
// aGraph: its manager's graph by index (a player's: 0 third person), -1 the one it shows.
std::vector<GraphMachine> GetGraphMachines(uint32_t aFormId, const std::string& acFilter, int aGraph = -1) noexcept;
// An expression modifier's clone in the actor's graphs and its compiled expressions (59688, 59684): its update
// evaluates them unchecked (59686), so a clone with expressions and no set faults (docs/re/systems/behaviour-expressions.md).
struct GraphExpressionModifier
{
    uint32_t Graph = 0; // its manager's graph index
    std::string Behaviour;
    std::string Name;
    int32_t Expressions = 0;
    bool Enabled = false;
    bool CloneCompiled = false;
    bool TemplateCompiled = false;
    uintptr_t Clone = 0;
};
// Every expression modifier clone in all of the actor's graphs (each behaviour's template-to-clone map, 58359), each
// behaviour once per graph; nullopt when the actor or its graph manager is not there.
std::optional<std::vector<GraphExpressionModifier>> GetGraphExpressionModifiers(uint32_t aFormId) noexcept;
// An input event into one graph, through BShkbAnimationGraph::SendEvent (63591) and its hooks: whether a node took it.
bool SendGraphEvent(BShkbAnimationGraph* apGraph, const BSFixedString& acEvent) noexcept;

struct GraphWriter
{
    std::string Project;
    std::string Variable;
    std::string ProjectName; // the project's variable at the node's index
    std::string Behaviour;
    std::string Node;
    int32_t Index = -1;
};
std::vector<GraphWriter> GetGraphWriters(uint32_t aFormId) noexcept;
// The player's conversation (MenuTopicManager): the speaker and the options in menu order.
struct DialogueOption
{
    std::string Text;
    uint32_t Topic = 0;
    uint32_t Info = 0;
    uint32_t Quest = 0;
};
struct DialogueState
{
    bool MenuOpen = false; // the manager's flag
    uint32_t Speaker = 0;  // form id, 0 without one
    bool SkipHead = false; // the list's first node is not an option
    std::vector<DialogueOption> Options;
    // The menu's SWF (DialogueMenu.as), -1 without the menu: whether a pick is taken, its eMenuState, the selection.
    int32_t AllowProgress = -1;
    int32_t SwfState = -1;
    int32_t Selected = -1;
    uint32_t CursorTopic = 0; // the highlighted option's topic (its entry's topicIndex in the list)
    int32_t CursorIndex = -1; // the highlighted option's place in the list (two lines of a topic are two options)
    uint32_t CurrentInfo = 0; // MenuTopicManager's currentTopicInfo and lastTopicInfo, form ids
    uint32_t LastInfo = 0;
    // MenuTopicManager +0xB0..+0xBB by name, and +0x30 rootTopicInfo (a line's choices): why a conversation waits.
    std::vector<std::pair<const char*, bool>> Flags;
    uint32_t RootInfo = 0;
    // Where the list build (35287) takes choices from: the picked option (+0x18), else the last selected (+0x38); and
    // the speaker still talking when its conversation ended (+0x6C). dialogue.md, "A start during the NPC's last line".
    uint32_t PickedInfo = 0;
    bool PickedChoices = false;
    uint32_t LastSelectedInfo = 0;
    bool LastSelectedChoices = false;
    uint32_t LastSpeaker = 0;
};
DialogueState GetDialogue() noexcept;
// Says the option at this index as the menu's click does, with the menu open or not (MenuTopicManager::Pick).
bool PickDialogue(uint32_t aIndex) noexcept;
// The actor starts a conversation with the player, as a ForceGreet package ends (Actor::SetDialogueWithPlayer
// 37200 with force greet, through its hook).
bool ForceGreet(uint32_t aActorFormId) noexcept;
// The line the speaker would say for the topic to the player, judged for that player (a guest's character: as if it
// were the player, JudgedFor); none: no such forms. Its value: the line's form id, 0 for none.
std::optional<uint32_t> GetJudgedLine(uint32_t aTopic, uint32_t aSpeaker, uint32_t aPlayer) noexcept;
// Each condition of a dialogue line evaluated alone for the speaker and that player, judged for it as GetJudgedLine
// does (Idle holds the line's id): which one keeps a guest's character from the line.
std::vector<IdleCondition> CheckInfoConditions(uint32_t aInfo, uint32_t aSpeaker, uint32_t aPlayer) noexcept;
// A dialogue line's responses as the engine loads them for an option (TESTopicInfo::GetResponseList 25626, from its
// plugin record): the line whose data it uses, that one's file offset and each response's text (an empty text drops
// it from the option). None: no such line.
struct InfoResponses
{
    uint32_t DataInfo;
    uint32_t FileOffset;
    std::vector<std::string> Texts;
};
std::optional<InfoResponses> GetInfoResponses(uint32_t aInfo) noexcept;
// Whether the line is marked said (TESTopicInfo +0x3A), and setting it back (none: no such line).
std::optional<bool> SetInfoSaid(uint32_t aInfo, std::optional<bool> aSaid) noexcept;
// The player's actor value (a skill's level) and that skill's experience toward its next level.
float GetPlayerActorValue(uint32_t aIndex) noexcept;
// Any actor's (a copy's: what this game's scripts read of it).
float GetActorValue(uint32_t aActor, uint32_t aIndex) noexcept;
float GetPlayerSkillExperience(uint32_t aIndex) noexcept;
// How many times the player trained this level (PlayerCharacter +0x938), and setting it back.
uint32_t GetPlayerTrainings() noexcept;
void SetPlayerTrainings(uint32_t aCount) noexcept;
// The reference's or cell's owner (ExtraOwnership), loaded or not; 0: none or no such form.
uint32_t GetOwner(uint32_t aRefFormId) noexcept;
// Whether the player knows the form (a word of power learned: TESForm flag 0x40), and setting it back
// (TESForm::SetPlayerKnows, 14639).
std::optional<bool> GetPlayerKnows(uint32_t aFormId) noexcept;
bool SetPlayerKnows(uint32_t aFormId, bool aKnows) noexcept;
// The condition GetRelationshipRank (21679): aActor's relationship with aOther (-3 archnemesis to 4 lover); none for
// no such actor.
std::optional<int32_t> GetRelationshipRank(uint32_t aActor, uint32_t aOther) noexcept;
// The trespass rule's inputs for this game's player in aActor's cell (TESObjectCELL::IsTrespassing 18909, crime.md).
struct TrespassInputs
{
    uint16_t CellFlags{}; // 0x20 public (Cell.SetPublic), 0x40 kHandChanged: either one, no trespass
    bool Allowed{};      // TESObjectCELL::IsAllowedByOwner (18908)
    uint32_t Friendship{}; // PlayerCharacter::GetOwnerFriendship (40669) with the cell's owner, a faction
};
std::optional<TrespassInputs> GetTrespassInputs(uint32_t aActor) noexcept;
// A word of power's unlocked flag (0x10000), and setting it (14640).
std::optional<bool> GetUnlocked(uint32_t aFormId) noexcept;
bool SetUnlocked(uint32_t aFormId, bool aUnlocked) noexcept;

// What the player's camera shows: its mode, where it is and looks (the world camera's transform), what the
// crosshair is on, whom it follows and whether it sees them, and, given an actor, where its head is on screen and how
// far from the middle of the view.
struct CameraView
{
    uint32_t State = 0;         // TESCameraState::Id
    float Position[3]{};
    float Forward[3]{};         // the view's direction, a unit vector
    float Yaw = 0.f;            // degrees clockwise from north, as an actor's heading
    float Pitch = 0.f;          // degrees, positive looks down
    uint32_t Crosshair = 0;     // the reference under the crosshair, 0 for none
    uint32_t Following = 0;     // the actor the camera follows (PlayerCamera::cameraTarget), 0 for none
    float FollowedHead[3]{};    // its head node's (NPC Head [Head]) world position, or its position + 115
    std::optional<RayHit> Looking; // what the view meets, up to 4096 units ahead (CastRay's world)
    std::optional<RayHit> Sight;   // from the followed head to the camera: a hit puts the camera behind or inside
                                   // a wall, floor or ceiling
    bool TargetOnScreen = false;
    float TargetScreen[2]{};    // 0..1 from the left and the bottom
    float TargetOffCenter = 0.f; // degrees between the view and the target's head
};
std::optional<CameraView> GetCameraView(uint32_t aTargetFormId) noexcept;

// Where a reference is now: its first dynamic body for an object that has one (a held or flying bucket), else its own
// position; 0x14 the player. None if there is no such reference.
std::optional<std::array<float, 3>> ReferencePlace(uint32_t aFormId) noexcept;
// A reference's bodies woken where they are, still (bhkRigidBody::SetLinearVelocity 78089 activates): one the console
// moved sleeps in the air until something touches it, and falls from this.
bool WakeBodies(uint32_t aFormId) noexcept;
// The player's heading and pitch in degrees (z clockwise from north, x positive looking down): in first person, where
// its camera looks; on horseback the mount camera's heading.
std::optional<std::array<float, 2>> PlayerAngles() noexcept;

// What the player's melee swing would hit now (the engine's own cast, 38628's: GameSwingCast); none without a player.
std::optional<GameSwingCast::Cast> PlayerSwingCast(GameSwingCast::Reach aReach) noexcept;
// Turns the player so its eye (GetEyeVector's origin, where a swing starts) looks at that point, in first person.
bool AimPlayerEyeAt(const float acPoint[3]) noexcept;

// The MGEF ids of a spell's effects, in order.
std::vector<uint32_t> SpellEffects(uint32_t aSpellId) noexcept;
// Who commands an actor (a summon's caster) and whom it commands (MiddleProcess 0x218, 0x100).
struct Commanding
{
    uint32_t Commander{};
    std::vector<uint32_t> Commanded;
};
Commanding ReadCommanding(uint32_t aFormId) noexcept;

// Its ragdoll has its body (dead, knocked down, a kill move's victim): Actor::IsInRagdollState 37491.
bool IsInRagdollState(uint32_t aFormId) noexcept;

// What a cutscene does to this game's screen: the enabled controls (ControlMap, UEFlag bits), the forms of the
// image-space modifiers running (TES's list), and the camera's shake (strength and seconds left; 402622, 402623, set by
// ShakeCamera 33012).
struct ScreenState
{
    uint32_t Controls{};
    std::vector<uint32_t> Imods;
    float ShakeStrength{};
    float ShakeSeconds{};
};
ScreenState GetScreenState() noexcept;
// Queues a Papyrus call as a script's (GlobalCall): a global function, or a method on aSelf's script object.
bool QueuePapyrusCall(const std::string& acClass, const std::string& acFunction, std::optional<uint32_t> aSelf, const std::vector<LocalValue>& acArguments,
                      std::function<void(LocalValue)> aOnReturn = {}) noexcept;
// The game's window (Renderer window 0), or null before the renderer made it.
HWND GameWindow() noexcept;
} // namespace TestHarness::EngineCalls
