#!/usr/bin/env python3
"""Checks the layers in docs/architecture.md and the handler boundaries in docs/design/rewrite.md section 1.

A file's folder is its place: Code/plugin, Code/hooks, Code/adapters, Code/engine, Code/sync/<feature>, etc. This reads
every file's includes and prints what breaks the rules: the engine using anything of ours, core using a feature, sync
using the engine or hooks, two features using each other. An engine file naming our hooks' words (Hooks::, World,
Copy::, ...) fails too: a forced header (the PCH) reaches it with no include. So does an include string that two
layers both answer (the include roots are flat).
--strict fails on the rules marked "must be 0" and on a sync file outside a feature folder (scripts/check.sh runs it).
An engine port in sync must be exercised by a fake. Check its actual include under tests/fake; hook filenames
do not describe which operations the fake and the native adapter implement.
Encoding's three rules (docs/design/encoding-layout.md): it includes no layer above it; every Values/ header is named,
directly or through another value, by a messages file; a messages file is includes, its own top-level types, one
Payloads block, then its message lines.
    scripts/check_layout.py            # the summary
    scripts/check_layout.py --list     # every offending include
"""
import collections
import posixpath
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODE = ROOT / "Code"
LAYERS = ("sync", "hooks", "adapters", "engine", "plugin", "harness", "encoding", "network", "common", "base")
# Network exports Code/. Check layer-qualified imports, including relative paths. Retired
# game fixtures used flat engine and plugin search paths that these suites cannot see.
TEST_ROOTS = ("tests", "sync", "encoding", "network", "common", "")
FILE_HEADERS = {"fstream", "cstdio", "stdio.h", "filesystem", "experimental/filesystem"}
TEST_HELPERS = {
    "adapters/Saves/PrivateFiles.h",
    "engine/AddressLibrary.h",
    "engine/Animation/GraphModel.h",
    "engine/BSCore/LockOrderHistory.h",
    "harness/TestHarness/GaitMeasure.h",
    "harness/TestHarness/JsonReply.h",
    "harness/TestHarness/Play/ActionSteer.h",
    "harness/TestHarness/Play/BodyControl.h",
    "harness/TestHarness/Play/GraphSamples.h",
    "harness/TestHarness/Play/ScriptChecks.h",
    "harness/TestHarness/Play/ClipLine.h",
    "harness/TestHarness/Play/Scheduled.h",
    "harness/TestHarness/Play/Session.h",
    "hotreload/Request.h",
    "hotreload/HookSpace.h",  # The Windows unit runs VirtualAlloc without Skyrim or the loader.
    "hooks/Hooks/HookName.h",
    "hooks/BSCore/LockOrderAttribution.h",
    "plugin/Play/CoSave.h",
    "plugin/Play/LocalCharacters.h",
    "plugin/Play/SaveGate.h",
    "plugin/Ui/UiInput.h",  # Keyboard translation is supplied by the platform.
    "plugin/Ui/UiSnapshot.h",
}
TEST_SOURCES = ("_tests.cpp", "_flows.cpp")
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def place(relative):
    parts = relative.split("/")
    if parts[0] != "sync":
        return parts[0]
    if len(parts) == 2:
        return None
    return f"sync/{parts[1]}"


def collect():
    files = {}
    for layer in (*LAYERS, "hotreload", "vanilla_harness", "ui_models", "ui_workbench", "tests"):
        for path in sorted((CODE / layer).rglob("*")):
            if path.suffix in (".h", ".hpp", ".cpp"):
                relative = path.relative_to(CODE).as_posix()
                files[relative] = place(relative)
    return files


def resolve(include, source, files):
    # Resolve .. relative to each search root, including Code/ itself.
    include = include.replace("\\", "/")
    roots = TEST_ROOTS if source.startswith("tests/") else (*LAYERS, "", "tests")
    for root in (posixpath.dirname(source), *roots):
        candidate = posixpath.normpath(posixpath.join("Code", root, include)).removeprefix("Code/")
        if candidate in files:
            return candidate
    return None


def guide_issues(root):
    """Check the local inline links used by the architecture guide, including every feature port."""
    guide = root / "docs/architecture.md"
    if not guide.is_file():
        return ["missing docs/architecture.md"]
    links = set(re.findall(r"\]\(([^):#\s]+)(?:#[^)]+)?\)", guide.read_text(encoding="utf-8")))
    targets = {link: (guide.parent / link).resolve() for link in links}
    problems = sorted(f"missing target {link}" for link, path in targets.items() if not path.exists())
    ports = set((root / "Code/sync").glob("*/*Port.h"))
    for port in sorted(ports.difference(targets.values())):
        problems.append(f"unlinked port {port.relative_to(root).as_posix()}")
    return problems


def ports_without_fakes(files):
    """A feature can own any number of intercepts, including none. Its ports need a fake consumer."""
    ports = {path for path in files if re.fullmatch(r"sync/[^/]+/[^/]+Port\.h", path)}
    for source in files:
        if source.startswith("tests/fake/"):
            for include in INCLUDE.findall((CODE / source).read_text(errors="ignore")):
                ports.discard(resolve(include, source, files))
    return sorted(ports)


DECLARED = re.compile(r"^(?:struct|enum(?: class)?|using)\s+(\w+)", re.M)


def unreached_values(code=CODE):
    """Values/ headers no messages file names a type of, directly or through another value (a name, not an include)."""
    def words(path):
        return set(re.findall(r"\w+", COMMENTS.sub("", path.read_text(errors="ignore"))))
    values = {path: set(DECLARED.findall(path.read_text(errors="ignore"))) for path in (code / "encoding/Values").glob("*.h")}
    reached, frontier = set(), list((code / "encoding/Messages").glob("*.h"))
    while frontier:
        named = words(frontier.pop())
        for path, names in values.items():
            if path not in reached and names & named:
                reached.add(path)
                frontier.append(path)
    return sorted(path.relative_to(code).as_posix() for path in set(values) - reached)


MESSAGE_LINE = re.compile(r"struct \w+ final : MessageOf<[\w:]+, k\w+> \{\};$")


def misshapen_messages(code=CODE):
    """Lines in a messages file after its Payloads block that are neither a message line nor its comment."""
    found = []
    for path in sorted((code / "encoding/Messages").glob("*.h")):
        lines = path.read_text(errors="ignore").splitlines()
        start = next((i for i, line in enumerate(lines) if line.startswith("} // namespace Payloads")), len(lines))
        found += [(path.relative_to(code).as_posix(), i + 1) for i, line in enumerate(lines[start + 1:], start + 1)
                  if line.strip() and not line.startswith("//") and not MESSAGE_LINE.match(line)]
    return found


# Our hooks' words, which no engine file may use (comments and includes aside): the hook framework, sync's World
# (not an engine member or function file named World), the copy rows.
HOOK_WORDS = re.compile(r"\b(?:HOOK_ID|TrampolineOf|Hooks::|Initializer|World::|World(?=\s*[&*]\s*\w)|Copy::)")
RUN_NAME = re.compile(r"\b20\d{6}-\d{6}\b")
COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/|^\s*#\s*include[^\n]*", re.S | re.M)


def engine_hook_words(files, code=CODE):
    """Engine files that name our hooks' words: with no include of ours, a forced header brought them in."""
    found = []
    for source in files:
        if source.startswith("engine/"):
            text = COMMENTS.sub("", (code / source).read_text(errors="ignore"))
            found += [(source, word) for word in sorted(set(HOOK_WORDS.findall(text)))]
    return found


def named_runs(files, code=CODE):
    """Lines that name a live run. The source keeps the engine fact, docs/re/systems the run that showed it."""
    return [(source, number) for source in files
            for number, line in enumerate((code / source).read_text(errors="ignore").splitlines(), 1)
            if RUN_NAME.search(line)]


def ambiguous_includes(files):
    """Headers two layers both answer to the same include string: <X/Y.h> in Code/sync and Code/hooks."""
    by_name = collections.defaultdict(list)
    for relative in files:
        layer, _, name = relative.partition("/")
        if layer in LAYERS and relative.endswith((".h", ".hpp")):
            by_name[name].append(layer)
    return sorted((name, layers) for name, layers in by_name.items() if len(layers) > 1)


def is_feature(place):
    return place.startswith("sync/") and place not in ("sync/core", "sync/game")


# A forward declaration does not establish ownership. Test-only friends used to give
# fixtures a second input path even though production never included a test header.
STRING = re.compile(r'"(?:\\.|[^"\\\n])*"')
DEFINED_TYPE = re.compile(r"\b(?:class|struct)\s+(\w+)\s*(?:final\s*)?(?:\{|:(?!:))")
FRIEND_TYPE = re.compile(r"\bfriend\s+(?:(?:class|struct)\s+)?(?:::)?(?:Coop::)?(\w+(?:::\w+)*)\s*;")
FRIEND_MEMBER = re.compile(r"\bfriend\s+[^;{}()]*?\s+(?:::)?(?:Coop::)?(\w+(?:::\w+)*)::\w+\s*\(")


# Only top-level feature headers advertise values or native interfaces.
RULE = re.compile(r"sync/[^/]+/rules/")
VALUE = re.compile(r"sync/[^/]+/[^/]*(?:Types|Values)\.h$")
INTERFACE = re.compile(r"sync/[^/]+/[^/]*(?:Port|Callbacks?|Exchange)\.h$")


def import_error(source, origin, included, target):
    if origin == "tests":
        if target in TEST_ROOTS or target.startswith("sync/") or included in TEST_HELPERS:
            return None
        return "offline test reaches a native layer"
    if target == "tests" or included.endswith(TEST_SOURCES):
        return "production includes tests"
    if origin == "engine" and target not in ("engine", "common", "base"):
        return "the engine uses hooks, sync or another higher layer"
    if origin == "plugin" and included.startswith("harness/TestHarness/Play/"):
        return "plugin uses test-only admission or console commands"
    if source.startswith("plugin/Play/") and target == "harness":
        return "player input depends on the harness"
    # A hook calls the live adapters itself. Inputs.h hands them out; the game and its rules stay out of reach.
    if (origin == "hooks" and target not in ("hooks", "engine", "adapters", "common", "base")
            and included != "plugin/Play/Inputs.h"):
        return "an intercept reaches beyond the engine, the adapters and hook support"
    if origin == "encoding" and target not in ("encoding", "common", "base"):
        return "encoding uses a layer above it"

    if origin == "sync/core" and (is_feature(target) or target == "sync/game"):
        return "core uses a feature or game"
    if is_feature(origin) and target == "sync/game":
        return "a feature uses game, the wiring"
    if origin.startswith("sync/") and target in ("engine", "hooks", "adapters", "plugin", "harness"):
        return "sync uses the engine, hooks, adapters, plugin or harness"

    value = included.startswith("encoding/Values/") or VALUE.match(included)
    if VALUE.match(source) and not value:
        return "sync value header includes something other than values"
    # Worker exchanges carry immutable jobs or captured values. They cannot include a feature or a rule.
    if INTERFACE.match(source) and not (value or INTERFACE.match(included)):
        return "port or callback header exposes more than values, callbacks or ports"
    # Narrow native helpers. ProcAddress resolves typed exports from an already loaded module.
    if origin == "adapters" and included in {"common/ScopedSet.h", "common/NoCopyMove.h", "common/ProcAddress.h",
                                             "common/WorkerView.h", "common/DeferredRelease.h",
                                             "common/DeleteSignal.h", "common/WornStacks.h",
                                             "common/AliasArrayWalks.h", "common/ClipHolds.h"}:
        return None
    if origin == "adapters" and target not in ("adapters", "engine"):
        if target == "sync/game" or not (value or INTERFACE.match(included)):
            return "adapter uses more than values, callbacks or ports"
    if RULE.match(source):
        helper = RULE.match(included) and target in (origin, "sync/core", "sync/party")
        if not (value or helper):
            return "rule uses more than values or pure helpers"
    if is_feature(origin) and is_feature(target) and target not in (origin, "sync/party") and not value:
        return "a feature uses another feature's private header"


# A detour replaces the function entry. The plugin must connect all consumers through one hook.
DETOUR = re.compile(r"\bstruct\s+(\w+)\s*:\s*(?:public\s+)?(?:Hooks::)?Detour\s*<\s*(\d+|SkyrimRuntime::\w+)\s*>")
INSTANTIATION = re.compile(r"\bInstall\s*<\s*(\w+)\s*<\s*(\d+)\s*(?:,\s*[\w:]+)?\s*>\s*>")
RUNTIME_ID = re.compile(r"constexpr uint32_t (\w+) = Version == std::array\{([0-9, ]+)\} \? (\d+) : (\d+);")


def runtime_sites(code, version):
    header = code / "engine/RuntimeVersion.h"
    if not header.exists():
        return {}
    return {"SkyrimRuntime::" + name: yes if ".".join(parts.split(", ")) == version else no
            for name, parts, yes, no in RUNTIME_ID.findall(header.read_text())}


def hook_sites(text, constants):
    """Both the layout gate and the engine reference must account for every kind of detour."""
    for pattern in (DETOUR, INSTANTIATION):
        for name, site in pattern.findall(text):
            yield name, constants.get(site, site)


# Count every conditional in production, including observer imports. Lower the ceiling when a gate goes away.
HARNESS_LIMIT = 53
HARNESS_OBSERVERS = {
    "adapters/Combat/Hits.cpp": ("adapters/Diagnostics/Outcomes.h", "g_outcomeObserver"),
    "adapters/Dialogue/Speech.cpp": ("adapters/Diagnostics/Outcomes.h", "g_outcomeObserver"),
    "adapters/Magic/Projectiles.cpp": ("adapters/Diagnostics/Outcomes.h", "g_outcomeObserver"),
    "plugin/Play/Runtime.cpp": ("adapters/Diagnostics/Outcomes.h", "Native::g_outcomeObserver"),
    "adapters/Animation/ActorAnimation.cpp": ("adapters/Animation/GraphObserver.h", "g_graphObserver"),
    "adapters/Animation/GraphPlayback.cpp": ("adapters/Animation/GraphObserver.h", "g_graphObserver"),
    "adapters/Interface/Presentation.cpp": ("adapters/Interface/WindowObserver.h", "g_windowObserver"),
    "adapters/Pairs/Actions.cpp": ("adapters/Pairs/ActionObserver.h", "g_actionObserver"),
    "adapters/Scripts/NativeCalls.cpp": ("adapters/Scripts/ScriptObserver.h", "g_scriptObserver"),
    "hooks/Intercepts/Combat.cpp": ("Intercepts/Observers.h", "g_swingObserver"),
    "hooks/Intercepts/Graphs.cpp": ("Intercepts/Observers.h", "g_eventObserver"),
    "hooks/Intercepts/Quests.cpp": ("Intercepts/Observers.h", "g_questObserver"),
    "hooks/Intercepts/References.cpp": ("Intercepts/Observers.h", "g_changeObserver"),
    "hooks/Intercepts/Screen.cpp": ("Intercepts/Observers.h", "g_hudObserver"),
    "adapters/Animation/ClipFiles.cpp": ("adapters/Animation/GraphObserver.h", "g_clipObserver"),
    "plugin/Play/Online.cpp": ("Play/OnlineObserver.h", "g_onlineObserver"),
    "hooks/Intercepts/Ui.cpp": ("Intercepts/Observers.h", "Hooks::g_inputObserver"),
    "plugin/Ui/UiService.cpp": ("Ui/LayoutObserver.h", "Ui::g_layoutObserver"),
}
# The two lifecycle bindings are the only production entry points. Only the harness installs trace detours.
HARNESS_SETUP = {
    "plugin/Plugin.cpp": ("#include <TestHarness/TestHarness.h>",
                          "constexpr auto kPoll = &TestHarness::Poll; #else "
                          "constexpr auto kPoll = &Coop::Runtime::OnlineFrame;"),
    "plugin/skse_entry.cpp": ("#include <TestHarness/TestHarness.h>",
                              "TestHarness::Configure(pluginDirectory);"),
}
# Only pass existing facts. No arbitrary expressions, calls, stores, or decisions based on a callback's result.
FACT = r"(?:\*?\w+(?:(?:\.|->)\w+)*|channel->recorder\.get\(\))"
OBSERVATION = re.compile(
    r"if \(const auto\*? observe = ((?:\w+::)?g_\w+Observer)\.load\(\)"
    r"(?:; observe(?: && !?(?:\w+(?:\.\w+)*|SkyrimRuntime::QuestReferences\[I\]\.marker))+)?\) "
    rf"observe(?:->\w+)?\((?:{FACT}(?:, {FACT})*)?\);"
)


def allowed_gate(source, body):
    if body in HARNESS_SETUP.get(source, ()):
        return True
    if source not in HARNESS_OBSERVERS:
        return False
    header, slot = HARNESS_OBSERVERS[source]
    if body == f"#include <{header}>":
        return True
    call = OBSERVATION.fullmatch(body)
    return call is not None and call[1] == slot


OBSERVER_ACCESS = re.compile(r"\bg_\w+Observer\b")


def harness_gates(source, text):
    """Yield the source line and verdict for every production use, including unsupported preprocessor forms."""
    watched = ("COOP_TEST_HARNESS", "TraceDetours.h", "Install<Trace::")
    if not any(token in text for token in watched) and not OBSERVER_ACCESS.search(text):
        return
    clean = re.sub(r"//[^\n]*|/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), text, flags=re.S)
    start, body = None, []
    for number, line in enumerate(clean.splitlines(), 1):
        line = line.strip()
        if start is not None:
            if line == "#endif":
                yield start, allowed_gate(source, " ".join(body))
                start = None
            else:
                body.extend(line.split())
        elif line == "#if COOP_TEST_HARNESS":
            start, body = number, []
        elif any(token in line for token in watched):
            yield number, False
        # TraceDetours.h can only be included by the harness. Its internal calls cannot reach player builds.
        elif (source != "hooks/Intercepts/TraceDetours.h" and OBSERVER_ACCESS.search(line)
              and not line.startswith("extern std::atomic<")):
            yield number, False
    if start is not None:
        yield start, False


def main(argv):
    files = collect()
    findings = collections.defaultdict(lambda: collections.defaultdict(list))
    features = collections.defaultdict(list)
    definitions_by_feature = collections.defaultdict(set)
    friends = []
    detours = collections.defaultdict(list)
    gates = []
    constants = runtime_sites(CODE, "1.7.104.0")
    for source, origin in files.items():
        if origin is None:
            continue
        text = (CODE / source).read_text(errors="ignore")
        if origin not in ("tests", "harness", "vanilla_harness"):
            gates.extend((source, line, allowed) for line, allowed in harness_gates(source, text))
        if source.startswith("hooks/Intercepts/"):
            definitions = COMMENTS.sub("", text)
            for _, site in hook_sites(definitions, constants):
                detours[site].append(source)
        if is_feature(origin):
            declarations = COMMENTS.sub("", STRING.sub("", text))
            definitions_by_feature[origin].update(DEFINED_TYPE.findall(declarations))
            for pattern in (FRIEND_TYPE, FRIEND_MEMBER):
                friends.extend((source, origin, name) for name in pattern.findall(declarations))
        for include in INCLUDE.findall(text):
            if origin.startswith("sync/") and include in FILE_HEADERS:
                findings["sync opens files (must be 0)"][origin, "file I/O"].append((source, include))
            included = resolve(include, source, files)
            target = files.get(included) if included else None
            if not target:
                continue
            error = import_error(source, origin, included, target)
            if error:
                findings[error + " (must be 0)"][origin, target].append((source, included))
            if origin != target and is_feature(origin) and is_feature(target):
                features[origin, target].append((source, included))

    duplicates = {site: sources for site, sources in detours.items() if len(sources) > 1}
    print(f"{len(duplicates):5}  duplicate native detour sites (must be 0)")
    for site, sources in sorted(duplicates.items()):
        print(f"         {site}: {', '.join(sorted(sources))}")
    external_friends = [(source, name) for source, origin, name in friends
                        if name == "Game" or name not in definitions_by_feature[origin]]
    failed = bool(findings or external_friends or duplicates)
    print(f"{len(gates):5}  production harness gates (limit {HARNESS_LIMIT})")
    failed |= len(gates) > HARNESS_LIMIT
    for source, line, allowed in gates:
        if not allowed:
            print(f"         {source}:{line}: expected a single observer call or reviewed harness setup")
            failed = True
    print(f"{len(external_friends):5}  features granting private access outside the feature (must be 0)")
    for source, name in sorted(external_friends):
        advice = "use GameLoop for lifecycle methods" if name == "Game" else "use the public feature interface"
        print(f"         {source} grants access to {name} ({advice})")
    findings["two features use each other"] = {pair: uses for pair, uses in features.items()
                                               if (pair[1], pair[0]) in features}
    unplaced = sorted(name for name, target in files.items() if target is None)
    listing = "--list" in argv
    for title, found in findings.items():
        includes = sum(len(uses) for uses in found.values())
        print(f"{includes:5}  {title}")
        for (origin, target), uses in sorted(found.items(), key=lambda item: -len(item[1])):
            print(f"         {len(uses):4}  {origin} -> {target}")
            if listing:
                for source, included in uses:
                    print(f"                 {source} includes {included}")
    misplaced = sorted(name for name, layer in files.items() if layer != "tests" and name.endswith(TEST_SOURCES))
    print(f"{len(misplaced):5}  test sources outside Code/tests (must be 0)")
    for name in misplaced:
        print(f"         {name}")
    print(f"{len(unplaced):5}  files in Code/sync outside a feature folder (must be 0)")
    for name in unplaced:
        print(f"         {name}")
    words = engine_hook_words(files, CODE)
    print(f"{len(words):5}  engine files that name our hooks' words (must be 0)")
    for source, word in words:
        print(f"         {source}: {word}")
    ambiguous = ambiguous_includes(files)
    print(f"{len(ambiguous):5}  include strings two layers answer (must be 0)")
    for name, layers in ambiguous:
        print(f"         {name}: {', '.join(layers)}")
    issues = guide_issues(ROOT)
    print(f"{len(issues):5}  docs/architecture.md missing links or targets (must be 0)")
    for issue in issues:
        print(f"         {issue}")
    missing_fakes = ports_without_fakes(files)
    print(f"{len(missing_fakes):5}  sync ports with no include in Code/tests/fake (must be 0)")
    for name in missing_fakes:
        print(f"         {name}")
    unreached = unreached_values(CODE)
    print(f"{len(unreached):5}  Values/ headers no messages file names (must be 0)")
    for name in unreached:
        print(f"         {name}")
    misshapen = misshapen_messages(CODE)
    print(f"{len(misshapen):5}  messages-file lines after the Payloads block that are not message lines (must be 0)")
    for name, line in misshapen:
        print(f"         {name}:{line}")
    runs = named_runs(files, CODE)
    print(f"{len(runs):5}  lines in Code that name a live run (must be 0)")
    for name, line in runs:
        print(f"         {name}:{line}")
    sizes = collections.Counter(target for target in files.values() if target)
    print("\nfiles per place: " + ", ".join(f"{target} {n}" for target, n in sorted(sizes.items())))
    return 1 if "--strict" in argv and (failed or misplaced or unplaced or issues or missing_fakes or words or ambiguous
                                       or unreached or misshapen or runs) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
