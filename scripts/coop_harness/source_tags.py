"""Changed-source selection (`coop_test.py affected`): a changed file's tags pick the scenarios to run. A file takes
its folder's tags, unless it is listed below (by path without extension, so a .h and its .cpp share a line) or matches
a pattern. `core` asks for the full suite before a release; `set()` means no duo flow covers it. A new file needs a
line only if its folder's tags are wrong for it (`affected --check`, part of scripts/check.sh)."""
from fnmatch import fnmatchcase

# The deepest folder that holds the file decides.
FOLDER_TAGS = {
    "Code/.clang-format": {"core"},
    "Code/base": {"core"},
    "Code/common": {"core"},
    "Code/encoding": {"core"},
    "Code/encoding/Messages": {"core"},
    "Code/encoding/Structs": {"core"},
    "Code/encoding/Wire": {"core"},
    "Code/engine": {"core"},
    "Code/engine/AI": {"ai", "movement", "scripts"},
    "Code/engine/ActorHooks": {"ai", "combat", "hands", "movement", "spawn", "values"},
    "Code/engine/Animation": {"animation", "hands", "movement"},
    "Code/engine/BSCore": {"core"},
    "Code/engine/BSGraphics": {"core"},
    "Code/engine/BSInput": {"hands", "input", "magic", "scripts"},
    "Code/engine/BSRandom": {"core"},
    "Code/engine/BSSystem": {"core"},
    "Code/engine/Bridges": {"core"},
    "Code/engine/Camera": {"camera", "combat", "scripts"},
    "Code/engine/Combat": {"ai", "combat"},
    "Code/engine/Components": {"ai", "inventory", "magic", "quest", "spawn"},
    "Code/engine/Effects": {"magic", "values"},
    "Code/engine/Events": {"core"},
    "Code/engine/ExtraData": {"ai", "inventory", "objects"},
    "Code/engine/Fixes": {"cells"},
    "Code/engine/Forms": {"core"},
    "Code/engine/Havok": {"animation", "combat", "movement"},
    "Code/engine/Hooks": {"core"},
    "Code/engine/Interface": {"dialogue", "input", "menus", "scripts", "ui"},
    "Code/engine/Magic": {"combat", "magic"},
    "Code/engine/Misc": {"core"},
    "Code/engine/NetImmerse": {"core"},
    "Code/engine/Papyrus": {"scripts"},
    "Code/engine/Projectiles": {"combat", "magic"},
    "Code/engine/ReferenceHooks": {"core"},
    "Code/engine/Sky": {"cells", "world"},
    "Code/external": {"core"},
    "Code/harness/HotReload": {"core", "reload"},
    "Code/harness/TestHarness": {"core"},
    "Code/hotreload": {"core", "reload"},
    "Code/network": {"core"},
    "Code/plugin": {"core"},
    "Code/plugin/Debug": {"ui"},
    "Code/plugin/Diagnostics": set(),
    "Code/plugin/Ui": {"session", "ui"},
    "Code/sync": {"core"},
    "Code/sync/actorstate": {"ai"},
    "Code/sync/animation": {"animation", "hands", "movement"},
    "Code/sync/characters": {"spawn"},
    "Code/sync/combat": {"combat"},
    "Code/sync/core": {"core"},
    "Code/sync/crime": {"crime"},
    "Code/sync/death": {"death"},
    "Code/sync/dialogue": {"dialogue"},
    "Code/sync/followers": {"followers"},
    "Code/sync/game": {"core"},
    "Code/sync/items": {"inventory"},
    "Code/sync/join": {"join"},
    "Code/sync/magic": {"magic"},
    "Code/sync/mounts": {"mounts", "movement"},
    "Code/sync/movement": {"movement"},
    "Code/sync/physics": {"physics"},
    "Code/sync/ports": {"core"},
    "Code/sync/scripts": {"scripts"},
    "Code/sync/time": {"wait"},
    "Code/sync/tools": {"dev-commands"},
    "Code/sync/travel": {"ui", "world"},
    "Code/sync/world": {"objects", "world"},
    "Code/tests": {"spec"},
    "Code/ui_models": {"ui"},
    "Code/ui_workbench": {"ui"},
    "Code/vanilla_harness": {"core"},
    "Code/xmake.lua": {"core"},
    "scripts": {"core"},
    "xmake.lua": {"core"},
}

PATTERN_TAGS = [
    ("Code/*_tests.cpp", set()),  # unit tests beside the code: the gate runs them, no duo flow
]

# Files whose tags are not their folder's.
FILE_TAGS = {
    # Code/encoding
    "Code/encoding/ChatMessageTypes": {"session", "ui"},

    # Code/encoding/Messages
    "Code/encoding/Messages/ActivateRequest": {"objects"},
    "Code/encoding/Messages/AnnounceCharacterRequest": {"spawn"},
    "Code/encoding/Messages/AuthenticationRequest": {"restart", "session"},
    "Code/encoding/Messages/AuthenticationResponse": {"restart", "session"},
    "Code/encoding/Messages/CellStateRequest": {"cells", "objects", "world"},
    "Code/encoding/Messages/ContainerChangeRequest": {"inventory", "objects"},
    "Code/encoding/Messages/ContainerTransferRequest": {"inventory", "objects"},
    "Code/encoding/Messages/CrimeMessages": {"crime"},
    "Code/encoding/Messages/DeathMessages": {"death", "spawn", "values"},
    "Code/encoding/Messages/DroppedItems": {"inventory", "objects"},
    "Code/encoding/Messages/EnterCellRequest": {"cells"},
    "Code/encoding/Messages/FollowerMessages": {"followers"},
    "Code/encoding/Messages/JoinMessages": {"join"},
    "Code/encoding/Messages/LockChangeRequest": {"objects"},
    "Code/encoding/Messages/NotifyCharacterSpawn": {"spawn"},
    "Code/encoding/Messages/NotifyChatMessageBroadcast": {"session", "ui"},
    "Code/encoding/Messages/NotifyInventoryChanges": {"inventory"},
    "Code/encoding/Messages/NotifyPartyTravel": {"cells", "travel"},
    "Code/encoding/Messages/NotifyPlayerJoined": {"session"},
    "Code/encoding/Messages/NotifyPlayerLeft": {"session"},
    "Code/encoding/Messages/NotifyPlayerLevel": {"session", "ui"},
    "Code/encoding/Messages/NotifyReferencesMove": {"movement"},
    "Code/encoding/Messages/NotifyRemoveCharacter": {"spawn"},
    "Code/encoding/Messages/NotifyRemoveWaypoint": {"ui", "world"},
    "Code/encoding/Messages/NotifyRespawn": {"spawn", "values"},
    "Code/encoding/Messages/NotifySetWaypoint": {"ui", "world"},
    "Code/encoding/Messages/NotifySettingsChange": {"session"},
    "Code/encoding/Messages/NotifyTimeScale": {"combat", "world"},
    "Code/encoding/Messages/NotifyTimeSettings": {"combat", "world"},
    "Code/encoding/Messages/NotifyWeatherChange": {"cells", "world"},
    "Code/encoding/Messages/PlayerLevelRequest": {"session", "ui"},
    "Code/encoding/Messages/ReferencesMoveRequest": {"movement"},
    "Code/encoding/Messages/RequestInventoryChanges": {"inventory"},
    "Code/encoding/Messages/RequestRemoveCharacter": {"spawn"},
    "Code/encoding/Messages/RequestRemoveWaypoint": {"ui", "world"},
    "Code/encoding/Messages/RequestRespawn": {"spawn", "values"},
    "Code/encoding/Messages/RequestSetWaypoint": {"ui", "world"},
    "Code/encoding/Messages/SendChatMessageRequest": {"session", "ui"},
    "Code/encoding/Messages/SetTimeCommandRequest": {"combat", "world"},
    "Code/encoding/Messages/SharedDialogue": {"dialogue"},
    "Code/encoding/Messages/StoryEventRequest": {"quest", "story", "world"},
    "Code/encoding/Messages/TimeScaleRequest": {"combat", "world"},
    "Code/encoding/Messages/TravelMessages": {"cells", "travel", "world"},
    "Code/encoding/Messages/WaitMessages": {"wait"},
    "Code/encoding/Messages/WeatherRegionRequest": {"cells", "world"},
    "Code/encoding/Messages/WorldState": {"objects", "quest", "world"},

    # Code/encoding
    "Code/encoding/PartySize": {"session"},

    # Code/encoding/Structs
    "Code/encoding/Structs/ActionEvent": {"animation", "hands", "movement"},
    "Code/encoding/Structs/ActorAiState": {"ai"},
    "Code/encoding/Structs/ActorData": {"spawn"},
    "Code/encoding/Structs/ActorStatePart": {"animation", "combat", "hands"},
    "Code/encoding/Structs/ActorValues": {"values"},
    "Code/encoding/Structs/ActorWhereabouts": {"cells", "spawn"},
    "Code/encoding/Structs/AnimationVariables": {"animation", "hands", "movement"},
    "Code/encoding/Structs/BodyFrame": {"physics"},
    "Code/encoding/Structs/DialogueOption": {"dialogue"},
    "Code/encoding/Structs/Faction": {"ai"},
    "Code/encoding/Structs/Factions": {"ai"},
    "Code/encoding/Structs/GridCellCoords": {"cells"},
    "Code/encoding/Structs/Inventory": {"inventory"},
    "Code/encoding/Structs/MagicEquipment": {"inventory", "magic"},
    "Code/encoding/Structs/Movement": {"movement"},
    "Code/encoding/Structs/Perks": {"magic", "rewards", "scripts", "values"},
    "Code/encoding/Structs/PlayerKnowledge": {"inventory", "join", "save"},
    "Code/encoding/Structs/PlayerRecord": {"join"},
    "Code/encoding/Structs/Recipe": {"inventory"},
    "Code/encoding/Structs/RecordPart": {"ai", "spawn"},
    "Code/encoding/Structs/ReferenceUpdate": {"animation", "movement"},
    "Code/encoding/Structs/Rotator2_NetQuantize": {"movement"},
    "Code/encoding/Structs/ScriptValue": {"scripts"},
    "Code/encoding/Structs/SystemQuestState": {"join", "magic", "save", "scripts"},
    "Code/encoding/Structs/TimeModel": {"world"},
    "Code/encoding/Structs/Tints": {"spawn"},
    "Code/encoding/Structs/Vector3_NetQuantize": {"movement"},
    "Code/encoding/Structs/WeaponState": {"hands", "magic"},

    # Code/engine/AI
    "Code/engine/AI/FollowerTargets": {"ai", "followers", "movement", "scripts"},

    # Code/engine
    "Code/engine/Actor": {"ai", "combat", "hands", "movement", "spawn", "values"},
    "Code/engine/ActorValueEvents": {"combat", "values"},
    "Code/engine/AiStateEvents": {"ai"},
    "Code/engine/Animation": {"animation", "hands", "movement"},
    "Code/engine/AnimationFileManager": {"animation", "hands", "movement"},
    "Code/engine/AnimationObjects": {"animation", "hands", "movement"},
    "Code/engine/BGSCreatedObjectManager": {"inventory", "spawn", "world"},
    "Code/engine/BSAnimationGraphManager": {"animation", "hands", "movement"},
    "Code/engine/BSTimer": {"combat", "world"},

    # Code/engine/Bridges
    "Code/engine/Bridges/AnimationBody": {"animation", "hands", "movement"},
    "Code/engine/Bridges/BodyBridge": {"physics"},
    "Code/engine/Bridges/BugReportBridge": set(),
    "Code/engine/Bridges/ContainerItems": {"inventory", "objects"},
    "Code/engine/Bridges/CrimeBridge": {"crime"},
    "Code/engine/Bridges/DialogueBridge": {"dialogue"},
    "Code/engine/Bridges/FaceGenSystem": {"spawn"},
    "Code/engine/Bridges/GuestEngine": {"cells", "inventory", "objects", "quest", "scripts", "world"},
    "Code/engine/Bridges/GuestEngineBodies": {"objects", "physics"},
    "Code/engine/Bridges/HostEngine": {"cells", "inventory", "objects", "quest", "world"},
    "Code/engine/Bridges/HostEngineBodies": {"objects", "physics"},
    "Code/engine/Bridges/HostEngineContainers": {"inventory"},
    "Code/engine/Bridges/JoinBridge": {"join"},
    "Code/engine/Bridges/JoinKnowledge": {"inventory", "join", "save"},
    "Code/engine/Bridges/LooseItems": {"inventory", "objects", "physics"},
    "Code/engine/Bridges/PapyrusService": {"reload", "scripts"},
    "Code/engine/Bridges/ReferenceBodies": {"objects", "physics"},
    "Code/engine/Bridges/SteamBridge": {"steam"},
    "Code/engine/Bridges/WaitBridge": {"wait"},

    # Code/engine
    "Code/engine/CheckedPlacement": {"join", "movement"},
    "Code/engine/ContainerEvents": {"inventory", "objects"},
    "Code/engine/CopyAiState": {"ai", "combat", "movement"},
    "Code/engine/CopyPackage": {"ai"},
    "Code/engine/CreationStart": {"join"},
    "Code/engine/Crime": {"crime"},
    "Code/engine/DragonSouls": {"dragonborn", "join"},
    "Code/engine/EffectEvents": {"magic"},
    "Code/engine/EquipManager": {"hands", "inventory", "magic"},
    "Code/engine/FactionEvents": {"ai"},
    "Code/engine/FarAnimations": {"animation", "hands", "movement"},
    "Code/engine/FormChangeRows": {"objects", "spawn", "world"},
    "Code/engine/FormFactory": {"objects", "spawn", "world"},
    "Code/engine/FormState": {"objects", "spawn", "world"},
    "Code/engine/Forms": {"objects", "spawn", "world"},

    # Code/engine/Forms
    "Code/engine/Forms/ActorValueInfo": {"values"},
    "Code/engine/Forms/AlchemyItem": {"inventory", "magic"},
    "Code/engine/Forms/BGSAction": {"animation"},
    "Code/engine/Forms/BGSBaseAlias": {"quest"},
    "Code/engine/Forms/BGSEncounterZone": {"spawn", "world"},
    "Code/engine/Forms/BGSHeadPart": {"spawn"},
    "Code/engine/Forms/BGSLocation": {"quest", "world"},
    "Code/engine/Forms/BGSOutfit": {"inventory", "spawn"},
    "Code/engine/Forms/BGSPerk": {"rewards", "scripts", "values"},
    "Code/engine/Forms/BGSStoryManagerTree": {"quest", "scripts"},
    "Code/engine/Forms/EffectSetting": {"magic"},
    "Code/engine/Forms/EnchantmentItem": {"inventory", "magic"},
    "Code/engine/Forms/FormChanges": {"objects", "world"},
    "Code/engine/Forms/IngredientItem": {"inventory", "magic"},
    "Code/engine/Forms/MagicItem": {"inventory", "magic"},
    "Code/engine/Forms/Script": {"scripts"},
    "Code/engine/Forms/SpellItem": {"inventory", "magic"},
    "Code/engine/Forms/TESActorBase": {"spawn"},
    "Code/engine/Forms/TESAmmo": {"combat", "inventory"},
    "Code/engine/Forms/TESFaction": {"ai"},
    "Code/engine/Forms/TESGlobal": {"world"},
    "Code/engine/Forms/TESIdleForm": {"animation"},
    "Code/engine/Forms/TESLevItem": {"inventory", "magic", "objects", "world"},
    "Code/engine/Forms/TESLeveledList": {"objects", "world"},
    "Code/engine/Forms/TESNPC": {"spawn"},
    "Code/engine/Forms/TESObjectARMO": {"inventory"},
    "Code/engine/Forms/TESObjectCELL": {"cells", "objects", "world"},
    "Code/engine/Forms/TESObjectWEAP": {"combat", "inventory"},
    "Code/engine/Forms/TESPackage": {"ai"},
    "Code/engine/Forms/TESQuest": {"quest", "quests", "scripts"},
    "Code/engine/Forms/TESRace": {"magic", "spawn"},
    "Code/engine/Forms/TESShout": {"dragonborn", "magic"},
    "Code/engine/Forms/TESTopic": {"dialogue"},
    "Code/engine/Forms/TESTopicInfo": {"dialogue"},
    "Code/engine/Forms/TESWeather": {"cells", "world"},
    "Code/engine/Forms/TESWorldSpace": {"cells", "world"},

    # Code/engine
    "Code/engine/GlobalEvents": {"quest", "world"},

    # Code/engine/Havok
    "Code/engine/Havok/AnimationGraphState": {"animation", "combat", "hands", "movement"},
    "Code/engine/Havok/BShkbAnimationGraph": {"animation", "combat", "hands", "movement"},
    "Code/engine/Havok/bhkCollision": {"animation", "combat", "movement", "objects", "physics"},

    # Code/engine
    "Code/engine/HitVisualsRules": {"magic"},
    "Code/engine/IAnimationGraphManagerHolder": {"animation", "hands", "movement"},
    "Code/engine/IFormFactory": {"spawn", "world"},
    "Code/engine/LoadGameEvents": {"steam"},
    "Code/engine/MenuEvents": {"join", "menus"},

    # Code/engine/Misc
    "Code/engine/Misc/ActorKnowledge": {"ai", "dialogue", "objects"},
    "Code/engine/Misc/ActorState": {"hands", "movement"},
    "Code/engine/Misc/ActorValueOwner": {"values"},
    "Code/engine/Misc/AliasNames": {"quest", "spawn"},
    "Code/engine/Misc/BGSStoryManager": {"quest", "scripts"},
    "Code/engine/Misc/BGSWorldLocation": {"ai", "dialogue", "objects"},
    "Code/engine/Misc/BSScript": {"quest", "scripts"},
    "Code/engine/Misc/GameVM": {"quest", "scripts"},
    "Code/engine/Misc/IMovementInterface": {"movement"},
    "Code/engine/Misc/IMovementState": {"movement"},
    "Code/engine/Misc/IPostAnimationChannelUpdateFunctor": {"animation", "hands", "movement"},
    "Code/engine/Misc/InventoryEntry": {"inventory"},
    "Code/engine/Misc/JudgedFor": {"dialogue", "quest", "scripts"},
    "Code/engine/Misc/JudgedRules": {"dialogue", "quest", "scripts"},
    "Code/engine/Misc/Lock": {"ai", "dialogue", "objects"},
    "Code/engine/Misc/MenuTopicManager": {"ai", "dialogue", "objects"},
    "Code/engine/Misc/MiddleProcess": {"ai", "combat", "magic"},
    "Code/engine/Misc/NativeFunction": {"scripts"},
    "Code/engine/Misc/PartyArrivals": {"cells", "story"},
    "Code/engine/Misc/StoryEvents": {"quest", "story", "world"},
    "Code/engine/Misc/SubtitleManager": {"ai", "dialogue", "objects"},
    "Code/engine/Misc/TintMask": {"spawn"},

    # Code/engine/Papyrus
    "Code/engine/Papyrus/BodyScripts": {"dragonborn", "rewards", "scripts"},
    "Code/engine/Papyrus/GuestScripts": {"quest", "quests", "scripts"},
    "Code/engine/Papyrus/ItemEvents": {"quest", "quests", "scripts"},
    "Code/engine/Papyrus/PartyNatives": {"dragonborn", "rewards", "scripts"},
    "Code/engine/Papyrus/PartyNativesScope": {"dragonborn", "rewards", "scripts"},
    "Code/engine/Papyrus/WorldEvents": {"quest", "quests", "scripts"},

    # Code/engine
    "Code/engine/PlayerCharacter": {"cells", "combat", "session", "spawn", "values"},
    "Code/engine/PlayerCollision": {"cells", "movement"},
    "Code/engine/PlayerEvents": {"magic", "scripts", "session", "spawn"},
    "Code/engine/PlayerHands": {"physics"},
    "Code/engine/QuestChanges": {"quest"},
    "Code/engine/QuestEvents": {"quest"},
    "Code/engine/ReferenceEvents": {"cells", "objects", "world"},
    "Code/engine/ReferenceStates": {"objects", "world"},
    "Code/engine/References": {"ai", "movement", "objects", "spawn"},
    "Code/engine/RefrInteraction": {"movement"},
    "Code/engine/SaveGameHooks": {"save"},
    "Code/engine/SaveLoad": {"objects", "reload", "spawn", "world"},
    "Code/engine/SaveLoadManager": {"join", "save"},
    "Code/engine/ScriptAssignments": {"quest"},
    "Code/engine/TimeManager": {"world"},

    # Code/harness/TestHarness
    "Code/harness/TestHarness/AnimationTrace": {"animation", "combat"},
    "Code/harness/TestHarness/BodyTrace": {"physics"},
    "Code/harness/TestHarness/ChangeLog": {"objects", "world"},
    "Code/harness/TestHarness/CommandsCrime": {"crime"},
    "Code/harness/TestHarness/CommandsInput": {"hands", "input", "magic", "movement"},
    "Code/harness/TestHarness/CommandsSession": {"reload", "session"},
    "Code/harness/TestHarness/CommandsStaging": {"ai", "core", "inventory", "movement", "ui"},
    "Code/harness/TestHarness/CommandsWorld": {"ai", "animation", "core", "dialogue", "inventory", "objects", "quest", "scripts", "world"},
    "Code/harness/TestHarness/DeafDevices": {"input"},
    "Code/harness/TestHarness/HudMessages": {"scripts"},
    "Code/harness/TestHarness/InputTrace": {"input"},
    "Code/harness/TestHarness/Knowledge": {"inventory", "save"},
    "Code/harness/TestHarness/PlayerEvents": {"scripts"},
    "Code/harness/TestHarness/PlayerInput": {"combat", "dialogue", "hands", "input", "magic", "movement", "objects"},
    "Code/harness/TestHarness/QuestFragments": {"quest", "scripts"},
    "Code/harness/TestHarness/Session": {"session"},

    # Code/plugin
    "Code/plugin/CoSave": {"join", "save"},
    "Code/plugin/RenderSystemD3D11": {"ui"},
    "Code/plugin/SkyrimVM64": {"scripts"},

    # Code/sync/actorstate
    "Code/sync/actorstate/ActorStateService": {"ai", "animation", "combat", "hands", "spawn"},
    "Code/sync/actorstate/ActorValueService": {"values"},
    "Code/sync/actorstate/ActorValuesComponent": {"spawn", "values"},
    "Code/sync/actorstate/DeathActions": {"combat", "values"},
    "Code/sync/actorstate/HealthChangeEvent": {"values"},
    "Code/sync/actorstate/HostValues": {"values"},
    "Code/sync/actorstate/IActorState": {"core"},
    "Code/sync/actorstate/PerkService": {"magic", "rewards", "scripts", "values"},

    # Code/sync/animation
    "Code/sync/animation/ActorStateRules": {"animation", "combat", "hands", "movement"},
    "Code/sync/animation/GraphStreamService": {"ai", "animation", "cells", "combat", "movement", "spawn"},
    "Code/sync/animation/IActorAnimation": {"core"},
    "Code/sync/animation/KnockReplay": {"death", "physics"},
    "Code/sync/animation/LocalAnimationComponent": {"animation", "hands", "movement", "spawn"},
    "Code/sync/animation/NodeMemory": {"animation", "core", "hands", "movement"},
    "Code/sync/animation/RemoteAnimationComponent": {"animation", "hands", "movement", "spawn"},
    "Code/sync/animation/ScriptAnimationEvent": {"objects", "scripts"},
    "Code/sync/animation/SpawnGraphStateComponent": {"spawn"},

    # Code/sync/characters
    "Code/sync/characters/ActorDeathChangeEvent": {"combat", "spawn", "values"},
    "Code/sync/characters/ActorValueChangeEvent": {"spawn", "values"},
    "Code/sync/characters/CharacterService": {"ai", "animation", "cells", "combat", "dialogue", "movement", "spawn"},
    "Code/sync/characters/CharacterServiceLooks": {"ai", "animation", "cells", "combat", "dialogue", "movement", "spawn"},
    "Code/sync/characters/CharacterServicePlacement": {"ai", "animation", "cells", "combat", "dialogue", "movement", "spawn"},
    "Code/sync/characters/CharacterServiceSpawn": {"ai", "animation", "cells", "combat", "dialogue", "movement", "spawn"},
    "Code/sync/characters/ClaimService": {"kill-move", "physics", "spawn"},
    "Code/sync/characters/HostCharacters": {"cells", "movement", "spawn"},
    "Code/sync/characters/HostClaims": {"kill-move", "physics", "spawn"},
    "Code/sync/characters/HostRecords": {"join"},
    "Code/sync/characters/IActorIdentity": {"core"},
    "Code/sync/characters/OwnerPlaceComponent": {"cells", "movement", "spawn"},
    "Code/sync/characters/ReferenceJumpEvent": {"cells", "movement", "spawn"},
    "Code/sync/characters/ReferenceLoadedEvent": {"cells", "movement", "spawn"},

    # Code/sync/combat
    "Code/sync/combat/AddTargetEvent": {"magic"},
    "Code/sync/combat/CombatComponent": {"combat", "spawn"},
    "Code/sync/combat/GuestTraps": {"combat", "traps"},
    "Code/sync/combat/HitRules": {"combat", "values"},
    "Code/sync/combat/HostAggro": {"aggro", "combat", "party-aggro"},
    "Code/sync/combat/HostTakeBacks": {"combat", "kill-move", "physics"},
    "Code/sync/combat/HostTraps": {"combat", "traps"},
    "Code/sync/combat/IActorCombat": {"core"},
    "Code/sync/combat/KillMoveService": {"combat", "kill-move"},
    "Code/sync/combat/PartyThreat": {"aggro", "combat", "party-aggro"},
    "Code/sync/combat/TrapEvents": {"combat", "traps"},
    "Code/sync/combat/TrapRules": {"combat", "traps"},

    # Code/sync/core
    "Code/sync/core/CharacterRecords": {"join"},
    "Code/sync/core/CopyClock.cpp": {"movement", "spawn"},
    "Code/sync/core/CopyClock.h": {"movement"},
    "Code/sync/core/CopyRecords": {"ai", "spawn"},
    "Code/sync/core/Counters": set(),
    "Code/sync/core/DifficultyChangeEvent": {"session"},
    "Code/sync/core/FormIdComponent": {"spawn"},
    "Code/sync/core/HostPlayers": {"session"},
    "Code/sync/core/ItemIds": {"inventory", "objects"},
    "Code/sync/core/JoinRefusal": {"restart", "session"},
    "Code/sync/core/JoinStatus": {"session"},
    "Code/sync/core/LocalComponent": {"spawn"},
    "Code/sync/core/MenuEvent": {"join", "menus"},
    "Code/sync/core/MessageTrail": set(),
    "Code/sync/core/PlayerArrivedEvent": {"cells", "spawn"},
    "Code/sync/core/PlayerComponent": {"spawn"},
    "Code/sync/core/PlayerDeathEvent": {"death"},
    "Code/sync/core/PlayerFormChangeEvent": {"session", "spawn"},
    "Code/sync/core/PlayerLooksChangeEvent": {"join", "magic", "scripts", "spawn"},
    "Code/sync/core/PlayerProgressEvent": {"combat", "join", "rewards"},
    "Code/sync/core/PlayerService": {"session", "spawn", "values"},
    "Code/sync/core/PlayerTravelQueuedEvent": {"cells", "travel"},
    "Code/sync/core/Profile": set(),
    "Code/sync/core/RecipeBook": {"inventory"},
    "Code/sync/core/RemoteComponent": {"spawn"},
    "Code/sync/core/ScriptValues": {"scripts"},
    "Code/sync/core/SessionLeavingEvent": {"join", "session"},
    "Code/sync/core/SessionNoticeEvent": {"steam", "ui"},
    "Code/sync/core/SessionService": {"session"},
    "Code/sync/core/Trail": set(),

    # Code/sync/crime
    "Code/sync/crime/ICrimeBridge": {"core"},

    # Code/sync/dialogue
    "Code/sync/dialogue/HostConversation": {"dialogue", "scripts"},
    "Code/sync/dialogue/IActorSpeech": {"core"},
    "Code/sync/dialogue/IDialogueBridge": {"core"},
    "Code/sync/dialogue/PartyOptionText": {"dialogue", "ui"},

    # Code/sync/game
    "Code/sync/game/GuestService": {"quest", "scripts", "session", "world"},
    "Code/sync/game/HostGame": {"objects", "quest", "session", "spawn", "world"},
    "Code/sync/game/HostService": {"objects", "scripts", "session", "world"},
    "Code/sync/game/HostServiceReload": {"death", "join"},

    # Code/sync/items
    "Code/sync/items/ContainerChangeEvent": {"inventory", "objects"},
    "Code/sync/items/ContainerItems": {"inventory", "objects"},
    "Code/sync/items/EquipmentRepair": {"equipment", "inventory"},
    "Code/sync/items/HostItems": {"inventory", "objects"},
    "Code/sync/items/HostPartyItems": {"inventory", "party-items"},
    "Code/sync/items/IActorItems": {"core"},
    "Code/sync/items/LooseItemEvents": {"inventory", "objects"},
    "Code/sync/items/LooseItems": {"inventory", "objects", "physics"},
    "Code/sync/items/Overrides": {"core"},
    "Code/sync/items/PartyItems": {"inventory", "party-items"},

    # Code/sync/join
    "Code/sync/join/GameLoadFailedEvent": {"death", "join"},
    "Code/sync/join/GameLoadedEvent": {"steam"},
    "Code/sync/join/GameSavingEvent": {"join", "save"},
    "Code/sync/join/GuestSaves": {"join", "save"},
    "Code/sync/join/HostSession": {"session"},
    "Code/sync/join/IJoinBridge": {"core", "join"},
    "Code/sync/join/ISteamBridge": {"core"},
    "Code/sync/join/SaveLibrary": {"join", "save"},
    "Code/sync/join/SaveList": {"join", "save"},
    "Code/sync/join/SaveNames": {"join", "save"},
    "Code/sync/join/SaveService": {"save"},
    "Code/sync/join/SaveStore": {"join", "save"},
    "Code/sync/join/SaveWrittenEvent": {"join", "save"},
    "Code/sync/join/SteamPacing": {"join", "steam"},
    "Code/sync/join/SteamService": {"steam"},

    # Code/sync/magic
    "Code/sync/magic/CastingSafety": {"combat", "magic"},
    "Code/sync/magic/EffectRules": {"combat", "magic"},
    "Code/sync/magic/IActorMagic": {"core"},
    "Code/sync/magic/ProjectileLaunchedEvent": {"combat", "magic"},
    "Code/sync/magic/SummonEvent": {"magic", "summon"},

    # Code/sync/mounts
    "Code/sync/mounts/MountService": {"animation", "cells", "movement", "spawn"},

    # Code/sync/movement
    "Code/sync/movement/CopyEase": {"movement", "physics"},
    "Code/sync/movement/IActorMovement": {"core"},
    "Code/sync/movement/InterpolationComponent": {"movement", "spawn"},
    "Code/sync/movement/MovementService": {"ai", "animation", "cells", "combat", "movement", "spawn"},

    # Code/sync/physics
    "Code/sync/physics/IBodyBridge": {"core", "physics"},
    "Code/sync/physics/PhysicsBodies": {"objects", "physics", "world"},

    # Code/sync/scripts
    "Code/sync/scripts/GuestScene": {"ai", "scripts", "travel"},
    "Code/sync/scripts/HostPlayerNatives": {"quest", "scripts"},
    "Code/sync/scripts/HostStory": {"quest", "story"},
    "Code/sync/scripts/OwnEvents": {"quest", "quests", "scripts"},
    "Code/sync/scripts/PartyNatives": {"dragonborn", "rewards", "scripts"},
    "Code/sync/scripts/PartyRules": {"dragonborn", "rewards", "scripts"},
    "Code/sync/scripts/StoryEventRules": {"quest", "story", "world"},
    "Code/sync/scripts/StoryEvents": {"quest", "story", "world"},
    "Code/sync/scripts/SystemQuestLearnedEvent": {"join", "magic", "scripts"},
    "Code/sync/scripts/SystemQuestService": {"join", "magic", "save", "scripts"},

    # Code/sync/time
    "Code/sync/time/CommandService": {"ui", "world"},
    "Code/sync/time/GuestClock": {"world"},
    "Code/sync/time/GuestWeather": {"cells", "world"},
    "Code/sync/time/HostClock": {"world"},
    "Code/sync/time/HostTimeScale": {"combat", "world"},
    "Code/sync/time/HostWeather": {"cells", "world"},
    "Code/sync/time/IWaitBridge": {"core"},
    "Code/sync/time/SetTimeCommandEvent": {"ui", "world"},
    "Code/sync/time/TimeScaleEvent": {"combat", "world"},
    "Code/sync/time/TimeScaleService": {"combat", "world"},

    # Code/sync/tools
    "Code/sync/tools/BugReportService": set(),  # GameTests bug_report_flows.cpp, no duo flow
    "Code/sync/tools/IBugReportBridge": {"core"},
    "Code/sync/tools/IDevToolsBridge": {"core"},
    "Code/sync/tools/ReportPaths": set(),

    # Code/sync/travel
    "Code/sync/travel/ArrivalStack": {"cells", "travel"},
    "Code/sync/travel/FastTravelEvent": {"travel", "world"},
    "Code/sync/travel/GuestLeash": {"cells", "travel"},
    "Code/sync/travel/HostArrivals": {"cells", "travel"},
    "Code/sync/travel/HostLeash": {"cells", "travel"},
    "Code/sync/travel/HostMap": {"map", "party-markers"},
    "Code/sync/travel/PartyMarkerService": {"map", "party-markers"},
    "Code/sync/travel/PartyMarkers": {"map", "party-markers"},
    "Code/sync/travel/PartySummonCommandEvent": {"travel", "ui"},
    "Code/sync/travel/TravelService": {"cells", "travel"},

    # Code/sync/world
    "Code/sync/world/GuestWorldState": {"cells", "inventory", "objects", "quest", "world"},
    "Code/sync/world/HostWorldState": {"cells", "inventory", "objects", "quest", "world"},
    "Code/sync/world/WorldStateLog": {"objects", "quest", "world"},

    # Code/ui_models
    "Code/ui_models/xmake": {"core", "ui"},

    # Code/ui_workbench
    "Code/ui_workbench/xmake": {"core", "ui"},
}



def tags_for(path):
    """The tags of a file (path relative to the repository, with /), or None when no folder holds it."""
    stem = path.rsplit(".", 1)[0] if "." in path.rsplit("/", 1)[-1][1:] else path
    for key in (path, stem):
        if key in FILE_TAGS:
            return FILE_TAGS[key]
    for pattern, tags in PATTERN_TAGS:
        if fnmatchcase(path, pattern):
            return tags
    folder = path
    while folder:
        if folder in FOLDER_TAGS:
            return FOLDER_TAGS[folder]
        folder = folder.rpartition("/")[0]
    return None


def all_tags():
    """Every tag set named here, with where it is named (for the check that each tag exists)."""
    return [*FOLDER_TAGS.items(), *PATTERN_TAGS, *FILE_TAGS.items()]
