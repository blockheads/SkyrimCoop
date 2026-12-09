#!/usr/bin/env python3
"""The engine split's moves (docs/design/engine-split.md, steps 8-10), by git mv so history follows.

Rerunnable: a move whose source is gone is skipped, so after merging a branch written against the old paths, run it
again and that branch's files move too (a new file in a moved folder, or matching a pattern below). It changes no
code but include strings and path mentions:

  step 8   the folders that move whole: Code/engine/<F>/ -> Code/hooks/<F>/ (BugReportBridge to the plugin)
  step 9   the rest of ours: Code/engine/<path> -> Code/hooks/<path>, same relative path, so include strings stay
  step 10  the engine-free rules -> Code/sync/<feature>/ (their includes rewritten); GraphReference.h to engine

  scripts/engine_split_move.py [8 9 10]      (no step: all three)
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODE = ROOT / "Code"

# Step 8: every file under them, whatever is there when the script runs.
WHOLE = ("Bridges", "Hooks", "ActorHooks", "ReferenceHooks", "Papyrus", "Fixes", "Copy")
# The plugin's, not hooks': the bug report reads the plugin's logs and UI.
TO_PLUGIN = ("Bridges/BugReportBridge.h", "Bridges/BugReportBridge.cpp")

# Step 9: ours by name anywhere in engine (step 6's hook halves, PR A's free functions)...
PATTERNS = (re.compile(r"Hooks\.cpp$"), re.compile(r"Calls\.(h|cpp)$"))
# ...and by list. Engine struct headers beside them (ActorMagicCaster.h, BSThread.h, ...) stay.
FILES = """
AI/FollowerTargets.cpp AI/FollowerTargets.h AI/KnockState.cpp AI/KnockState.h ActionClips.cpp ActionClips.h
ActorExtension.cpp ActorExtension.h ActorTokens.h ActorValueEvents.cpp ActorValueEvents.h AiStateEvents.cpp
AiStateEvents.h Audio/EmitterGuard.cpp BSCore/HangLockWatch.cpp BSCore/LockOrder.cpp BSCore/LockOrderAttribution.h
BSCore/lock_order_attribution_tests.cpp BSInput/BSInputDeviceManager.cpp BSSystem/BSTaskletManager.cpp
BSSystem/BSThread.cpp ClientPch.h Combat/HitOwnership.h Combat/PartyAggro.cpp Combat/PartyAggro.h
Combat/RidersPassThrough.cpp Combat/Traps.cpp Combat/Traps.h Combat/WorldHits.cpp Combat/WorldHits.h ConsoleHook.cpp
ConsoleHook.h ContainerCount.h ContainerEvents.cpp ContainerEvents.h CopyCombat.h CopyPackage.h CreationStart.cpp
CreationStart.h CriticalStage.cpp CriticalStage.h DragonSouls.cpp DragonSouls.h EffectEvents.cpp EffectEvents.h
Effects/SummonCreatureEffect.cpp ExActor.h FactionEvents.cpp FactionEvents.h FarAnimations.cpp FarAnimations.h
FormState.cpp FormState.h Forms/FormChanges.cpp Forms/FormChanges.h GlobalEvents.cpp GlobalEvents.h
Havok/CopyRagdollPhysics.cpp Havok/GraphCloneFixes.cpp Havok/GraphInternalState.cpp Havok/GraphInternalState.h
HeadEvents.cpp HiddenCopies.cpp HiddenCopies.h HookSwitch.cpp HookSwitch.h Interface/Menus/SkillsMenu.cpp
Interface/PartyMarkers.cpp Interface/PartyMarkers.h Interface/QuitToMainMenu.cpp LoadGameEvents.cpp LoadGameEvents.h
Magic/ActorMagicCaster.cpp MainLoopTasks.cpp MenuEvents.cpp MenuEvents.h Misc/AliasNames.cpp Misc/BGSStoryManager.cpp
Misc/JudgedFor.cpp Misc/JudgedFor.h Misc/KillMoveOdds.cpp Misc/StoryEvents.h OpenPose.h PlayerCollision.cpp
PlayerCollision.h PlayerEvents.cpp PlayerEvents.h PlayerHands.cpp PlayerHands.h PlayerSaveState.cpp PlayerSaveState.h
QuestEvents.cpp QuestEvents.h ReferenceEvents.cpp ReferenceEvents.h ReferenceStates.cpp ReferenceStates.h
RunningGame.cpp ScriptAssignments.h StealthEye.cpp StealthEye.h WornStacks.h container_count_tests.cpp
copy_package_tests.cpp open_pose_tests.cpp script_assignments_tests.cpp
worn_stacks_tests.cpp
""".split()
# Whole-file ours under a struct's name.
RENAMES = {"Projectiles/Projectile.cpp": "Projectiles/ProjectileHooks.cpp", "Forms/AlchemyItem.cpp": "Forms/CreatedItems.cpp"}

# Step 10: decisions with no Skyrim type, to the sync feature that makes them (with their tests). GuestNpcs,
# FreedWornList and MenuPauseRules stay: sync's safe lint (Code/sync/.clang-tidy) would need edits to them.
RULES = {
    "movement": "CheckedPlacement.h checked_placement_tests.cpp",
    "animation": "ClipHolds.h clip_holds_tests.cpp",
    "death": "CriticalStageRules.h critical_stage_tests.cpp",
    "world": "FormChangeRows.h form_change_rows_tests.cpp BaseChange.h base_change_tests.cpp",
    "items": "ItemChanges.h item_changes_tests.cpp ScriptEquips.h script_equips_tests.cpp",
    "characters": "DisplayNames.h",
    "magic": "HitVisualsRules.h hit_visuals_tests.cpp",
    "scripts": "QuestChanges.h quest_changes_tests.cpp QuestStarts.h quest_starts_tests.cpp Misc/PartyArrivals.h "
               "Misc/PartyArrivals.cpp Misc/party_arrivals_tests.cpp",
    "physics": "CollisionGroups.h ScriptMotion.h",
    "dialogue": "Misc/JudgedRules.h Misc/JudgedRules.cpp Misc/judged_rules_tests.cpp",
    "combat": "Misc/KillMoveOdds.h",
    "core": "Interface/MenuAutoClose.h Interface/menu_auto_close_tests.cpp",
}
# An engine fact found in sync: the reference count of the engine's graph.
TO_ENGINE = {"sync/animation/GraphReference.h": "engine/Animation/GraphReference.h"}

# Where path mentions are rewritten: build files, scripts, docs (not the RE journal, a record of what was read, nor
# the generated ENGINE_REFERENCE.md, nor progress.md, nor the plan written against the old paths).
TEXT_GLOBS = ("scripts/**/*.py", "scripts/**/*.sh", "Code/**/xmake.lua", "Code/**/.clang-tidy", "docs/**/*.md",
              "*.md", ".claude/**/*.md", ".claude/**/*.py")
TEXT_SKIP = ("docs/re/journal/", "docs/re/ENGINE_REFERENCE.md", "docs/progress.md", "docs/design/engine-split.md",
             "scripts/engine_split_move.py")


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True).stdout


def step8() -> dict[str, str]:
    moves = {}
    for folder in WHOLE:
        for path in sorted((CODE / "engine" / folder).rglob("*")):
            if path.is_file():
                relative = path.relative_to(CODE / "engine").as_posix()
                moves[f"engine/{relative}"] = f"{'plugin' if relative in TO_PLUGIN else 'hooks'}/{relative}"
    return moves


def step9() -> dict[str, str]:
    moves = {f"engine/{old}": f"hooks/{new}" for old, new in RENAMES.items()}
    moves |= {f"engine/{name}": f"hooks/{name}" for name in FILES}
    for path in sorted((CODE / "engine").rglob("*")):
        relative = path.relative_to(CODE / "engine").as_posix()
        if path.is_file() and not relative.startswith("Functions/") and any(p.search(path.name) for p in PATTERNS):
            moves[f"engine/{relative}"] = f"hooks/{relative}"
    return moves


def step10() -> dict[str, str]:
    moves = dict(TO_ENGINE)
    for feature, names in RULES.items():
        moves |= {f"engine/{name}": f"sync/{feature}/{Path(name).name}" for name in names.split()}
    return moves


def include_name(path: str) -> str:
    """How a file is included: its path under its layer's root (Code/<layer>)."""
    return path.split("/", 1)[1]


def code_files() -> list[Path]:
    return [p for p in CODE.rglob("*") if p.is_file() and p.suffix in (".h", ".cpp", ".inl", ".hpp")]


def rewrite_includes(renamed: dict[str, str]) -> int:
    pattern = re.compile(r'(#\s*include\s*[<"])(' + "|".join(re.escape(k) for k in sorted(renamed, key=len, reverse=True)) + r')([>"])')
    changed = 0
    for path in code_files():
        text = path.read_text(errors="surrogateescape")
        new = pattern.sub(lambda m: m.group(1) + renamed[m.group(2)] + m.group(3), text)
        if new != text:
            path.write_text(new, errors="surrogateescape")
            changed += 1
    return changed


def rewrite_mentions(moves: dict[str, str]) -> int:
    """Code/engine/<old> -> Code/<new> in build files, scripts and docs; also ../engine/<old> and a bare engine/<old>.
    A path without its extension (source_tags.py's keys) moves only when every file of that stem moved."""
    pairs = {old: new for old, new in moves.items()}
    stems: dict[str, set[str]] = {}
    for old, new in moves.items():
        stems.setdefault(old.rsplit(".", 1)[0], set()).add(new.rsplit(".", 1)[0])
    for stem, news in stems.items():
        siblings = [p for p in (CODE / stem).parent.glob(Path(stem).name + ".*")] if (CODE / stem).parent.exists() else []
        if len(news) == 1 and not siblings:
            pairs[stem] = next(iter(news))
    for folder in WHOLE:
        pairs[f"engine/{folder}"] = f"hooks/{folder}"
    keys = sorted(pairs, key=len, reverse=True)
    pattern = re.compile(r"(Code/|\.\./(?:\.\./)*|(?<![\w/.]))(" + "|".join(re.escape(k) for k in keys) + r")(?![\w])")
    changed = 0
    for glob in TEXT_GLOBS:
        for path in ROOT.glob(glob):
            relative = path.relative_to(ROOT).as_posix()
            if not path.is_file() or relative.startswith(TEXT_SKIP):
                continue
            text = path.read_text(errors="surrogateescape")
            new = pattern.sub(lambda m: m.group(1) + pairs[m.group(2)], text)
            if new != text:
                path.write_text(new, errors="surrogateescape")
                changed += 1
    return changed


def tag_hooks_folders() -> None:
    """source_tags.py: a Code/hooks folder takes the tags its Code/engine folder had (the deepest folder decides)."""
    tags = ROOT / "scripts/coop_harness/source_tags.py"
    text = tags.read_text()
    folders = sorted({p.parent.relative_to(CODE).as_posix() for p in (CODE / "hooks").rglob("*") if p.is_file()})
    for folder in folders:
        if f'"Code/{folder}":' in text:
            continue
        # The engine folder's tags, or its nearest parent's that has a line (as the deepest folder decides).
        engine = "Code/engine" + folder[len("hooks"):]
        while not (line := re.search(rf'^\s*"{re.escape(engine)}": (.*)$', text, re.M)):
            engine = engine.rsplit("/", 1)[0]
        # Sorted among the Code/hooks folder lines, else after Code/engine's.
        entries = list(re.finditer(r'^(\s*)"(Code/hooks[^"]*)": .*$', text, re.M))
        after = [m for m in entries if m.group(2) < f"Code/{folder}"]
        anchor = after[-1] if after else re.search(r'^(\s*)"Code/engine/?[^"/]*": .*$(?![\s\S]*^\s*"Code/engine/[^"/]*": )', text, re.M)
        indent = re.match(r"\s*", anchor.group(0)).group(0)
        text = text[: anchor.end()] + f'\n{indent}"Code/{folder}": {line.group(1)}' + text[anchor.end():]
    tags.write_text(text)


def run(moves: dict[str, str]) -> None:
    moves = {old: new for old, new in moves.items() if (CODE / old).is_file()}
    for old, new in moves.items():
        (CODE / new).parent.mkdir(parents=True, exist_ok=True)
        git("mv", f"Code/{old}", f"Code/{new}")
    renamed = {include_name(o): include_name(n) for o, n in moves.items() if include_name(o) != include_name(n)}
    renamed = {o: n for o, n in renamed.items() if o.endswith((".h", ".inl"))}
    included = rewrite_includes(renamed) if renamed else 0
    mentioned = rewrite_mentions(moves) if moves else 0
    if (CODE / "hooks").exists():
        tag_hooks_folders()
    print(f"{len(moves)} moved, includes rewritten in {included} files, paths in {mentioned}")


def main() -> int:
    steps = sys.argv[1:] or ["8", "9", "10"]
    for step in steps:
        run({"8": step8, "9": step9, "10": step10}[step]())
    return 0


if __name__ == "__main__":
    sys.exit(main())
