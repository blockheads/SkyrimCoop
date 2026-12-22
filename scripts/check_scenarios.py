#!/usr/bin/env python3
"""Check the approved duo decisions, authoring boundary and offline evidence without a game."""
import ast
import csv
import inspect
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
HARNESS = ROOT / "scripts/coop_harness"
AUDIT = ROOT / "docs/audit/duo-scenario-review-2026-12-15.md"
LEDGER = ROOT / "scripts/duo_scenarios.tsv"
ORIGIN = re.compile(r"^# (?:recorded: \S+\.jsonl, \d+ calls?|hand-written: \S.+)", re.M)
# Renamed since the review: the scenario and the feature it is under now.
RENAMED = {"guest-crosshair-skips-leaning-npc": ("guest-crosshair-finds-leaning-npc", "dialogue"),
           "greybeards-scene-casts-party": ("wedding-walks-both-players", "world")}
LOW_LEVEL = {"rpc", "sleep", "wait_for", "wait_on", "until", "tap_key", "console_on", "run_console",
             "player_command", "menu_var", "item_count", "read_status", "script_call", "player_script_call"}


def decisions(review):
    """Extract the signed-off names and merge targets independently of the implementation."""
    for section in review.split("### ")[1:]:
        section_feature = section.split()[0].lower()
        for bullet in section.split("\n- ")[1:]:
            title = re.match(r"(\*\*)?`([^`]+)`", bullet)
            name = title[2]
            if not title[1]:
                yield name, ("cut", "", "", frozenset())
                continue
            summary = " ".join(bullet.split())
            action = "rewrite" if summary.split(": ", 1)[1].startswith("rewrite") else "keep"
            target, feature = RENAMED.get(name, (name, section_feature))
            tiers = set()
            decision = summary.partition("Today:")[0]
            if "matrix suite" in decision:
                tiers.add("matrix")
            if any(word in decision for word in ("(gate today)", "takes the gate", "(gate)")):
                if "not a gate" not in decision and "off the gate" not in decision:
                    tiers.add("gate")
            yield name, (action, target, feature, tiers)
            for absorbed in re.findall(r"`([^`]+)`", summary.partition("Takes in:")[2]):
                yield absorbed, ("merge", target, feature, frozenset())


def ledger_problems(registry, rows, approved):
    seen = set()
    destinations = set()
    for row in rows:
        name = row["source"]
        if name in seen:
            yield f"duplicate audit source {name}"
        seen.add(name)
        fact = (row["decision"], row["destination"], row["feature"])
        if name not in approved or approved[name][:3] != fact:
            yield f"{name}: decision disagrees with the approved review"
            continue
        if not row["observations"].strip():
            yield f"{name}: no observations or cut reason"
        action, target, feature = fact
        tiers = approved[name][3]
        if row["gate_after"] != ("gate" if "gate" in tiers else ""):
            yield f"{name}: gate decision disagrees with the approved review"
        if action == "cut":
            continue
        if target not in registry:
            yield f"{name}: missing destination {target}"
            continue
        flow = registry[target]
        for stamp in filter(None, row["recordings"].split(",")):
            if stamp not in Path(inspect.getsourcefile(flow.run)).read_text():
                yield f"{target}: lost recording {stamp} from {name}"
        if action == "merge":
            continue
        destinations.add(target)
        if flow.feature != feature:
            yield f"{target}: expected feature {feature}"
        for tag in ("gate", "matrix"):
            if (tag in flow.tags) != (tag in tiers):
                yield f"{target}: unapproved {tag} change"
    for name in sorted(approved.keys() - seen):
        yield f"{name}: missing audit decision"
    for name in sorted(registry.keys() - destinations):
        yield f"{name}: unapproved registration"


def source_problems(text):
    if not ORIGIN.search(text):
        yield "missing recording or hand-written reason"
    tree = ast.parse(text)
    first = next((n for n in tree.body if isinstance(n, (ast.FunctionDef, ast.ClassDef))), None)
    if not isinstance(first, ast.FunctionDef) or first.name != "run" or ast.unparse(first.args) != "ctx":
        yield "start with def run(ctx)"
    elif len(first.body) == 1 and isinstance(first.body[0], (ast.Expr, ast.Return)):
        yield "show the action and its expected result in the scenario"
    lines = text.splitlines()
    for node in ast.walk(tree):
        if isinstance(node, ast.Constant) and isinstance(node.value, int):
            if lines[node.lineno - 1][node.col_offset:].lower().startswith("0x"):
                yield f"line {node.lineno}: give the game ID a name in actions"
        if isinstance(node, ast.Constant) and isinstance(node.value, str) and re.fullmatch("[0-9a-fA-F]{8}", node.value):
            yield f"line {node.lineno}: move the game ID into an action"
        if isinstance(node, ast.ImportFrom) and node.module and node.module.split(".")[0] in ("recorded", "evidence"):
            yield f"line {node.lineno}: move the implementation to actions"
        if isinstance(node, (ast.While, ast.Lambda)):
            yield f"line {node.lineno}: use named actions and observation checks"
        if isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name) and node.value.id == "ctx":
            yield f"line {node.lineno}: move ctx.{node.attr} into an action"
        if isinstance(node, ast.Call) and ast.unparse(node.func).split(".")[-1] in LOW_LEVEL:
            yield f"line {node.lineno}: move {ast.unparse(node.func)} into an action"


# Checks compare supplied readings. Keep their imports local to checks or to these data helpers.
CHECK_IMPORTS = {"bisect", "collections", "dataclasses", "itertools", "math", "re", "statistics"}


def check_problems(text):
    for node in ast.walk(ast.parse(text)):
        if isinstance(node, ast.ImportFrom) and node.level == 1:
            continue
        if isinstance(node, ast.ImportFrom):
            imports = ["." * node.level + (node.module or "")]
        elif isinstance(node, ast.Import):
            imports = [item.name for item in node.names]
        else:
            continue
        for name in imports:
            if name not in CHECK_IMPORTS:
                yield f"line {node.lineno}: check depends on {name}"


def requirements():
    root = ROOT / "docs/requirements"
    for path in root.glob("*/*.md"):
        name = path.relative_to(root).with_suffix("").as_posix()
        for key in re.findall(r"^\s*- \*\*([RE]\d+)\.", path.read_text(), re.M):
            yield f"{name}:{key}"


def problems(registry):
    approved = dict(decisions(AUDIT.read_text()))
    with LEDGER.open() as stream:
        rows = list(csv.DictReader(stream, delimiter="\t", quoting=csv.QUOTE_NONE))
    yield from ledger_problems(registry, rows, approved)
    required = set(requirements())
    tests = set()
    for flow in registry.values():
        path = Path(inspect.getsourcefile(flow.run))
        if path.stem != flow.name.replace("-", "_") or not flow.doc.strip() or not flow.tags:
            yield f"{flow.name}: missing metadata or mismatched filename"
        if not flow.requirements or set(flow.requirements) - required:
            yield f"{flow.name}: check requirements {set(flow.requirements) - required}"
        if not flow.tests:
            yield f"{flow.name}: missing offline tests"
        tests.update(flow.tests)
        for problem in source_problems(path.read_text()):
            yield f"{flow.name}: {problem}"
    for part in registry.launches.values():
        if part.feature == "recorded":
            yield f"{part.name}: promote recording to a reviewed feature or remove the draft"
        if bool(part.cell) != (part.fixture == "loaded") or (part.fixture == "saved-story" and not part.save):
            yield f"{part.name}: launch details disagree with {part.fixture}"
        if part.save and part.fixture not in {"scene", "saved-story"}:
            yield f"{part.name}: unexpected save"
        try:
            inspect.signature(part.run).bind(None)
        except TypeError as error:
            yield f"{part.name}: cannot run with only a Session ({error})"
    loader = unittest.TestLoader()
    for name in sorted(tests):
        if not name.startswith("test_") or not (HARNESS / (name + ".py")).is_file():
            yield f"unknown offline suite {name}"
        elif not loader.loadTestsFromName(f"coop_harness.{name}").countTestCases():
            yield f"empty offline suite {name}"
    yield from loader.errors
    for path in sorted((HARNESS / "checks").glob("*.py")):
        for problem in check_problems(path.read_text()):
            yield f"{path.name}: {problem}"


def main():
    from coop_harness.registrations import register_flows
    from coop_harness.registry import Registry

    registry = Registry()
    register_flows(registry)
    errors = list(problems(registry))
    for problem in errors:
        print(problem)
    if not errors:
        print(f"Checked {len(registry)} scenarios and {len(registry.launches)} required launches.")
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())
