#!/usr/bin/env bash
# Fetch the community RE references into reference/ (git-ignored). Re-run to update;
# pin CommonLibSSE by setting COMMONLIB_REF to a commit.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
mkdir -p "$ROOT/reference/AddressLibraryDatabase" "$ROOT/reference/plugins"

# Clones (shallow unless full history is wanted) or updates a GitHub repo at a ref.
fetch() {
    local repo="$1" dir="$2" ref="${3:-}"
    if [[ ! -d "$dir/.git" ]]; then
        git clone -q --depth 1 "https://github.com/$repo.git" "$dir"
    fi
    git -C "$dir" fetch -q --depth 1 origin ${ref:+"$ref"}
    git -C "$dir" checkout -q FETCH_HEAD
    echo "$repo: $(git -C "$dir" log -1 --format='%h %cs %s')"
}

# CommonLibSSE: engine classes, layouts, vtables, RTTI, RELOCATION_ID(SE, AE). powerof3's fork
# first; alandtse's NG has ~170 more AE IDs and some layout fixes (the ButtonEvent stride, PR #347),
# plus helpers powerof3's lacks (ButtonEvent::Create).
fetch powerof3/CommonLibSSE "$ROOT/reference/CommonLibSSE" "${COMMONLIB_REF:-}"
fetch alandtse/CommonLibSSE-NG "$ROOT/reference/CommonLibSSE-NG" "${COMMONLIB_NG_REF:-}"

# SKSE plugins that hook or call engine code we also touch: where someone else hooked an address
# and how. build_re_data.py adds "used by" lines to the annotations.
for repo in ersh1/Precision ersh1/TrueHUD ersh1/PairedAnimationImprovements aers/EngineFixesSkyrim64 powerof3/po3-Tweaks \
            powerof3/PapyrusExtenderSSE powerof3/Spell-Perk-Item-Distributor powerof3/FEC; do
    fetch "$repo" "$ROOT/reference/plugins/${repo#*/}"
done

# SkyMP: the other open-source Skyrim multiplayer. How it shows remote actors: engine AI left on,
# moved with keepOffsetFromActor/TranslateTo (skymp5-client/src/sync/movementApply.ts), hands forced by
# overriding DrawWeaponMagicHands' argument (skyrim-platform/.../FridaHooks.cpp). See
# docs/re/systems/actor-ai-and-copies.md.
fetch skyrim-multiplayer/skymp "$ROOT/reference/plugins/skymp"

# RaceMenu (skee64): a player's whole look saved and applied (skee64/PresetInterface.cpp: race, weight, head parts,
# morphs, tints by index, SetSkinFromTint; IPluginInterface.h's preset interface) and what it keeps in its co-save
# (main.cpp: morphs, sculpt, overlays, overrides, body morphs). The join flow's characters, docs/design/join-flow.md.
fetch expired6978/SKSE64Plugins "$ROOT/reference/plugins/SKSE64Plugins"

# Plugins that hook Character::UpdateAI's essential/protected upkeep (CalculateEssentialProtected, 37227) and
# its essential check (docs/re/systems/actor-ai-and-copies.md, the audit of UpdateAI's callees).
for repo in powerof3/EssentialsBeGone NoahBoddie/death-defiance-system; do
    fetch "$repo" "$ROOT/reference/plugins/${repo#*/}"
done

# Actor values: ActorValueGenerator hooks the actor value owner's base setter and 38468's modifiers.
fetch NoahBoddie/ActorValueGenerator "$ROOT/reference/plugins/ActorValueGenerator"

# Kill moves: Kaputt plays paired kill-move idles (AIProcess play-paired-idle 39256) and hooks the attack action
# where vanilla picks one (49170+0x435) and the hit (38627+0x4a8).
fetch Pentalimbed/kaputt "$ROOT/reference/plugins/kaputt"

# Plugin loading: LoadAccel indexes two linear scans on the data loader thread (the source-file-list table and the
# worldspace large-reference walk in TESObjectREFR::InitItemImpl 19507), the costs that grow with plugin count.
fetch HelloWorld-Z000/LoadAccel "$ROOT/reference/plugins/LoadAccel"

# Behaviour graph internals: Open Animation Replacer walks every node of a behaviour with the engine's own
# iterator (62942/62944, src/Offsets.h) and hooks project loading. hkxcmd's compat/ has the Havok 2010
# class layouts (hkbVariableBindingSet::Binding, FLAG_OUTPUT). docs/design/graph-replication.md.
fetch ersh1/OpenAnimationReplacer "$ROOT/reference/plugins/OpenAnimationReplacer"
fetch figment/hkxcmd "$ROOT/reference/plugins/hkxcmd"

# Dialogue (shared dialogue, docs/re/systems/dialogue.md): the vanilla DialogueMenu ActionScript (its list
# and TopicClicked callbacks), a plugin that hooks DialogueMenu::Accept and swaps TopicClicked, and plugins
# that drive MenuTopicManager (skipping lines, the topic list); moving during a conversation (its input
# remap, the skipped turn to the speaker) and unpaused menus; a plugin that hides, replaces and adds topics
# while the engine builds the list (MenuTopicManager::AddTopic).
for repo in Mardoxx/skyrimui DCCStudios/CHIM-Dialogue-TTS-Bridge JonathanFeenstra/InstantlySkipDialogueNG \
            Seb263/SkyrimSE_SmartTalk Vermunds/DialogueMovementEnabler-SE Vermunds/SkyrimSoulsRE \
            KrisV-777/Dynamic-Dialogue-Replacer; do
    fetch "$repo" "$ROOT/reference/plugins/${repo#*/}"
done

# Native compass marker layout and custom marker icons (party-markers.md).
fetch alexsylex/CompassNavigationOverhaul "$ROOT/reference/plugins/CompassNavigationOverhaul"
fetch Exit-9B/MapMarkerFramework "$ROOT/reference/plugins/MapMarkerFramework"

# Native combat target switching and damage/proximity threat (party-aggro.md).
fetch RedyellowUnit/SmartTargetingNPC "$ROOT/reference/plugins/SmartTargetingNPC"

# Combat behavior tree (combat-targets.md): melee advance radii, backoff, fallback, circling (CPR), the melee attack
# start and its range/angle check (SCAR). SE IDs; Fenix's RE.
for repo in max-su-2019/CombatPathingRevolution max-su-2019/SCAR; do
    fetch "$repo" "$ROOT/reference/plugins/${repo#*/}"
done

# Camera and controls (docs/research/party-freezes.md): how mods read "the player is taken over" with no cutscene
# state, from the player's own state: movement controls enabled, AI-driven, the furniture camera.
for repo in mwilsnd/SkyrimSE-SmoothCam ersh1/TrueDirectionalMovement; do
    fetch "$repo" "$ROOT/reference/plugins/${repo#*/}"
done

# Physics (docs/design/physics-sync.md): HIGGS and PLANCK (Skyrim VR, raw VR offsets, Havok 2010 names) read and drive
# rigid bodies: hard keyframes (hkpKeyFrameUtility::applyHardKeyFrame), motion types, Havok's world listeners (post
# simulation, island activation, contacts, the player's character proxy), ragdoll drivers and their bodies.
# DragAndDrop (1.6.1170, CommonLib) drives the vanilla grab: PlayerCharacter's mouse springs, a ragdoll's bodies.
for repo in adamhynek/higgs adamhynek/activeragdoll Gerkinfeltser/DragAndDrop; do
    fetch "$repo" "$ROOT/reference/plugins/${repo#*/}"
done

# Death and spectating (docs/design/death.md): actor camera targets and restoration, free camera lifecycle,
# and bleedout/recovery with combat disengagement. DDS and TrueHUD above cover life-state hooks and bleedout events.
for repo in NasiRawon/AlternateConversationCamera powerof3/PhotoMode KrisV-777/Acheron; do
    fetch "$repo" "$ROOT/reference/plugins/${repo#*/}"
done

curl -sfL -o "$ROOT/reference/AddressLibraryDatabase/skyrimae.rename" \
    https://raw.githubusercontent.com/meh321/AddressLibraryDatabase/main/skyrimae.rename
echo "meh321 names: $(wc -l < "$ROOT/reference/AddressLibraryDatabase/skyrimae.rename") entries"
# Every ID's offset in each AE version (1.6.317 on): turns an old hardcoded AE address into its ID
# (scripts/re/relib.py).
curl -sfL -o "$ROOT/reference/AddressLibraryDatabase/skyrimae.relib" \
    https://raw.githubusercontent.com/meh321/AddressLibraryDatabase/main/skyrimae.relib

GAME="${SKYRIM_GAME_DIR:-$(python3 "$ROOT/scripts/local_paths.py" SKYRIM_STEAM_GAME_DIR)}"
[[ -d "$GAME/src/skse64" ]] && echo "SKSE source: $GAME/src/skse64" \
    || echo "SKSE source missing: extract the SKSE 2.2.6 archive's src/ into $GAME"
