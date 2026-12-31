"""The layer rule (scripts/check_layout.py, docs/architecture.md): the engine uses nothing of ours; encoding's three rules."""
import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_layout  # noqa: E402

ENGINE_STRUCT = "#pragma once\nstruct Actor { int x; };\n"


def strict(files, *options):
    """check_layout --strict on a tree of files under Code/: its exit code and what it printed."""
    with tempfile.TemporaryDirectory() as directory:
        code = Path(directory)
        for name, text in files.items():
            (code / name).parent.mkdir(parents=True, exist_ok=True)
            (code / name).write_text(text)
        output = io.StringIO()
        with (mock.patch.object(check_layout, "CODE", code),
              mock.patch.object(check_layout, "guide_issues", return_value=[]),
              contextlib.redirect_stdout(output)):
            return check_layout.main(["--strict", *options]), output.getvalue()


class ArchitectureGuide(unittest.TestCase):
    def test_local_paths_must_resolve_and_each_port_needs_a_link(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            guide = root / "docs/architecture.md"
            guide.parent.mkdir()
            port = root / "Code/sync/items/ItemPort.h"
            port.parent.mkdir(parents=True)
            port.touch()
            guide.write_text("[old](../Code/Old.cpp) [site](https://example.org) [intro](#intro)")
            self.assertEqual(check_layout.guide_issues(root), [
                "missing target ../Code/Old.cpp",
                "unlinked port Code/sync/items/ItemPort.h",
            ])
            guide.write_text("[port](../Code/sync/items/ItemPort.h#L1) [dir](../Code/)")
            self.assertEqual(check_layout.guide_issues(root), [])


class RunNames(unittest.TestCase):
    def test_a_comment_names_the_fact_and_not_the_run(self):
        code, output = strict({"engine/Actor.h": ENGINE_STRUCT + "// drop 20261220-230407: it rolled\n"})
        self.assertEqual(code, 1)
        self.assertIn("engine/Actor.h:3", output)
        self.assertEqual(strict({"engine/Actor.h": ENGINE_STRUCT + "// It rolls (37309), form 20261220.\n"})[0], 0)


class HookSites(unittest.TestCase):
    def test_two_features_cannot_detour_the_same_site(self):
        files = {"hooks/Intercepts/Death.cpp": "struct Activate : Detour<24715> {};",
                 "hooks/Intercepts/Dialogue.cpp": "struct ActivateNpc : Hooks::Detour<24715> {};"}
        code, printed = strict(files)
        self.assertEqual(code, 1)
        self.assertIn("24715", printed)
        self.assertIn("Death.cpp", printed)
        self.assertIn("Dialogue.cpp", printed)

    def test_typed_task_and_named_runtime_detours_cannot_hide_duplicates(self):
        files = {"hooks/Intercepts/Tasks.cpp": "Install<EquipmentTask<38928, MagicEquipData>>();",
                 "hooks/Intercepts/Wait.cpp": "struct Confirm : public Detour<SkyrimRuntime::SleepWaitOk> {};",
                 "engine/RuntimeVersion.h": "inline constexpr uint32_t SleepWaitOk = Version == std::array{1, 7, 104, 0} ? 524025 : 0;"}
        self.assertEqual(strict(files)[0], 0)
        for site in (38928, 524025):
            files["hooks/Intercepts/Extra.cpp"] = f"struct Redundant : Detour<{site}> {{}};"
            self.assertEqual(strict(files)[0], 1)

    def test_match_instantiated_detours_but_ignore_comments_and_retired_hooks(self):
        files = {"hooks/Intercepts/Physics.cpp": "template <unsigned I> struct Change : Detour<I> {};\n"
                 "Install<Change<14607>>();\nInstall<Change<14608>>();",
                 "hooks/Intercepts/World.cpp": "// struct Old : Detour<14607> {};",
                 "hooks/Old.cpp": "struct Old : Detour<14607> {};"}
        self.assertEqual(strict(files)[0], 0)
        files["hooks/Intercepts/World.cpp"] += "\nstruct Change : Detour<14608> {};"
        self.assertEqual(strict(files)[0], 1)


class HarnessGates(unittest.TestCase):
    GRAPH = "adapters/Animation/GraphPlayback.cpp"
    STEP = ("#if COOP_TEST_HARNESS\n"
            "    if (const auto* observe = g_graphObserver.load())\n"
            "        observe->leave(s_replaying);\n"
            "#endif\n")

    def test_observe_one_native_call_with_existing_facts(self):
        calls = self.STEP.replace("leave(s_replaying)", "enter(s_replaying, apGraph)") + "apReal();\n" + self.STEP
        files = {self.GRAPH: calls,
                 "hooks/Intercepts/Ui.cpp": "#if COOP_TEST_HARNESS\n"
                 "if (const auto observe = Hooks::g_inputObserver.load(); observe && appChain)\n"
                 "    observe(*appChain, taken);\n#endif\n",
                 "harness/TestHarness/Log.h": "#if COOP_TEST_HARNESS\nstatic int counter;\n#endif\n"}
        code, report = strict(files)
        self.assertEqual(code, 0, report)
        self.assertIn("3  production harness gates", report)

    def test_observation_slots_do_not_leak_into_the_player_build(self):
        slot = "extern std::atomic<const OutcomeObserver*> g_outcomeObserver;\n"
        self.assertEqual(strict({"adapters/Diagnostics/Outcomes.h": slot})[0], 0)
        for line in ("auto* trace = g_outcomeObserver.load();", "Native::g_outcomeObserver.store(nullptr);",
                     "auto& renamed = g_unlistedObserver;"):
            with self.subTest(line=line):
                self.assertEqual(strict({"adapters/Combat/Hits.cpp": line})[0], 1)

    def test_no_second_path_or_state_in_production(self):
        for statement in ("return apReal();", "apReal(); observe->leave(s_replaying);", "thread_local int seen;",
                          "if (observe->leave(s_replaying)) return;", "observe->leave(++tick);",
                          "observe->leave(apReal());", "observe->leave(s_replaying); g_graphObserver.store(nullptr);"):
            with self.subTest(statement=statement):
                text = self.STEP.replace("observe->leave(s_replaying);", statement)
                code, report = strict({self.GRAPH: text})
                self.assertEqual(code, 1)
                self.assertIn(self.GRAPH + ":1", report)

    def test_only_reviewed_sources_and_preprocessor_forms(self):
        for directive in ("#ifdef COOP_TEST_HARNESS", "#if !COOP_TEST_HARNESS",
                          "#if COOP_TEST_HARNESS || EXTRA", "#elif COOP_TEST_HARNESS"):
            with self.subTest(directive=directive):
                text = self.STEP.replace("#if COOP_TEST_HARNESS", directive)
                self.assertEqual(strict({self.GRAPH: text})[0], 1)
        for text in ("return COOP_TEST_HARNESS ? 0 : apReal();", self.STEP.replace("#endif", ""),
                     self.STEP.replace("#endif", "#else\napReal();\n#endif"),
                     self.STEP.replace("g_graphObserver", "g_actionObserver")):
            self.assertEqual(strict({self.GRAPH: text})[0], 1)
        self.assertEqual(strict({"plugin/Play/Other.cpp": self.STEP})[0], 1)

    def test_extra_detour_declarations_and_install_are_both_harness_only(self):
        source = "hooks/Intercepts/Quests.cpp"
        declaration = "#include <Intercepts/TraceDetours.h>\n"
        install = "#if COOP_TEST_HARNESS\nInstall<Trace::FindFragment>();\n#endif\n"
        guarded = "#if COOP_TEST_HARNESS\n" + declaration + "#endif\n"
        self.assertEqual(strict({source: guarded + install})[0], 1)
        self.assertEqual(strict({"harness/TestHarness/Play/NativeProbes.cpp": declaration + install})[0], 0)
        self.assertEqual(strict({source: declaration + install})[0], 1)
        self.assertEqual(strict({source: guarded + "Install<Trace::FindFragment>();"})[0], 1)
        self.assertEqual(strict({source: guarded + install.replace("FindFragment", "Other")})[0], 1)

    def test_the_frame_binding_does_not_allow_a_second_frame_call(self):
        frame = ("#if COOP_TEST_HARNESS\nconstexpr auto kPoll = &TestHarness::Poll;\n#else\n"
                 "constexpr auto kPoll = &Coop::Runtime::OnlineFrame;\n#endif\n")
        self.assertEqual(strict({"plugin/Plugin.cpp": frame})[0], 0)
        self.assertEqual(strict({"plugin/Plugin.cpp": frame.replace("&TestHarness::Poll;", "TestHarness::Poll();")})[0], 1)

    def test_count_includes_imports_and_ignores_comments(self):
        header = "#if COOP_TEST_HARNESS\n#include <adapters/Animation/GraphObserver.h>\n#endif\n"
        text = "// COOP_TEST_HARNESS\n/*\n" + self.STEP + "*/\n" + header + self.STEP
        with mock.patch.object(check_layout, "HARNESS_LIMIT", 2):
            self.assertEqual(strict({self.GRAPH: text})[0], 0)
            code, report = strict({self.GRAPH: text + self.STEP})
            self.assertEqual(code, 1)
            self.assertIn("3  production harness gates (limit 2)", report)


class NativeUtilities(unittest.TestCase):
    def test_scoped_engine_calls_do_not_open_the_rest_of_common_to_adapters(self):
        files = {"common/ScopedSet.h": "", "common/NoCopyMove.h": "", "common/Unrelated.h": "",
                 "adapters/Read.cpp": "#include <ScopedSet.h>\n#include <NoCopyMove.h>"}
        self.assertEqual(strict(files)[0], 0)
        files["adapters/Read.cpp"] += "\n#include <Unrelated.h>"
        self.assertEqual(strict(files)[0], 1)


class PortCoverage(unittest.TestCase):
    def test_forwarding_hook_alone_cannot_exercise_a_port(self):
        result, text = strict({"sync/copy/CopyPort.h": "", "hooks/Copy/CopyPort.cpp": "#include <copy/CopyPort.h>"})
        self.assertEqual(result, 1)
        self.assertIn("sync/copy/CopyPort.h", text)

    def test_fake_uses_the_port_without_needing_a_hook_of_the_same_name(self):
        result, text = strict({"sync/copy/CopyPort.h": "", "sync/copy/rules/Seat.cpp": "",
                               "tests/fake/FakeActors.h": "#include <copy/CopyPort.h>"})
        self.assertEqual(result, 0, text)

    def test_an_unrelated_port_with_the_same_filename_cannot_stand_in(self):
        result, text = strict({"sync/copy/ActorPort.h": "", "sync/actors/ActorPort.h": "",
                               "tests/fake/FakeActors.h": "#include <actors/ActorPort.h>"})
        self.assertEqual(result, 1)
        self.assertIn("sync/copy/ActorPort.h", text)

    def test_a_pure_feature_needs_no_hook_or_port(self):
        result, text = strict({"sync/copy/rules/Head.cpp": "", "sync/party/rules/Payment.cpp": "",
                               "hooks/Copy/Perks.cpp": ""})
        self.assertEqual(result, 0, text)


class HandlerLayout(unittest.TestCase):
    def test_game_can_issue_the_loop_key_but_cannot_read_feature_internals(self):
        result, text = strict({"sync/core/GameLoop.h": "class GameLoop { friend class Game; };",
                               "sync/copy/Copies.h": "// friend class Game;"})
        self.assertEqual(result, 0, text)
        result, text = strict({"sync/copy/Copies.h": "class Copies { friend class Game; };"})
        self.assertEqual(result, 1)
        self.assertIn("sync/copy/Copies.h", text)

    def test_feature_private_access_stays_with_its_own_types(self):
        files = {"sync/inventory/Inventory.h": "class Inventory { friend class Coop::HostInventory; };",
                 "sync/inventory/HostInventory.h": "class HostInventory final : public Store {};",
                 "sync/inventory/Notes.cpp": '// friend class Foreign;\nconst char* example = "friend class Example;";'}
        result, text = strict(files)
        self.assertEqual(result, 0, text)
        files["sync/inventory/Inventory.h"] = "struct Orders; class Inventory { friend struct Orders; };"
        for owner in ("tests/fake/Orders.h", "sync/crime/Orders.h", "harness/Orders.h"):
            with self.subTest(owner=owner):
                result, text = strict({**files, owner: "struct Orders {};"})
                self.assertEqual(result, 1, text)
                self.assertIn("sync/inventory/Inventory.h", text)
                self.assertIn("Orders", text)

    def test_friend_member_respects_the_same_feature_boundary(self):
        for owner, expected in (("HostInventory", 0), ("Game", 1), ("Tests", 1), ("test::Probe", 1)):
            with self.subTest(owner=owner):
                code = f"class HostInventory {{}}; class Inventory {{ friend void {owner}::Poke(Inventory&); }};"
                result, text = strict({"sync/inventory/Inventory.h": code})
                self.assertEqual(result, expected, text)

    def assert_forbidden(self, source, header, include=None):
        code, printed = strict({source: f'#include "{include or header}"\n', header: ""}, "--list")
        self.assertEqual(code, 1, printed)
        self.assertIn(f"{source} includes {header}", printed)

    def test_installed_intercepts_only_use_hook_support_the_engine_and_the_live_adapters(self):
        hook = "hooks/Intercepts/Pickup.cpp"
        code, printed = strict({
            hook: '#include <Hooks/Detour.h>\n#include <Functions/Actor.h>\n#include "Pickup.h"\n'
                  '#include <Play/Inputs.h>\n#include <adapters/Inventory/PlacedItems.h>\n',
            "hooks/Intercepts/Pickup.h": "", "hooks/Hooks/Detour.h": "", "engine/Functions/Actor.h": "",
            "plugin/Play/Inputs.h": "", "adapters/Inventory/PlacedItems.h": "",
        })
        self.assertEqual(code, 0, printed)
        for header in ("sync/game/Game.h", "sync/inventory/InventoryTypes.h", "network/Link.h",
                       "encoding/Values/Holdings.h", "plugin/Play/Runtime.h", "harness/Helper.h"):
            with self.subTest(header=header):
                self.assert_forbidden(hook, header)

    def test_plugin_does_not_depend_on_local_admission(self):
        local = "harness/TestHarness/Play/LocalSession.h"
        for source in ("plugin/Plugin.cpp", "plugin/Play/Runtime.cpp"):
            self.assert_forbidden(source, local, "TestHarness/Play/LocalSession.h")
        self.assert_forbidden("plugin/Play/GameInput.h", "harness/TestHarness/TestHarness.h")

    def test_event_sinks_share_the_intercept_boundary(self):
        for source in ("hooks/ContainerEvents.cpp", "hooks/LoadGameEvents.cpp"):
            self.assert_forbidden(source, "sync/game/Game.h", "game/Game.h")

    def test_moving_an_intercept_cannot_grant_it_access_to_the_game(self):
        for header in ("game/Game.h", "inventory/InventoryCallbacks.h", "inventory/InventoryTypes.h",
                       "actor_values/ActorValues.h", "inventory/rules/Hand.h", "inventory/rules/Pickup.h"):
            with self.subTest(header=header):
                self.assert_forbidden("hooks/Inventory.cpp", f"sync/{header}", header)

    def test_hooks_cannot_address_feature_state_or_the_serial_inbox_by_another_name(self):
        for header in ("copy/Copies.h", "animation/HostGraphs.h", "movement/Motion.h", "core/Session.h",
                       "animation/HeldClipLoads.h"):
            self.assert_forbidden("hooks/New.cpp", f"sync/{header}", header)

    def test_game_connects_features_and_features_use_core_party_and_public_values(self):
        code, printed = strict({
            "sync/game/Game.cpp": "#include <mounts/Mounts.h>\n#include <core/Session.h>",
            "sync/mounts/Mounts.h": '#include "MountPort.h"\n#include <party/Activities.h>\n'
                                    '#include <core/Session.h>\n#include <actors/ActorTypes.h>',
            "sync/mounts/MountPort.h": "", "sync/party/Activities.h": "",
            "tests/fake/FakeMounts.h": "#include <mounts/MountPort.h>",
            "sync/core/Session.h": "", "sync/actors/ActorTypes.h": "",
        })
        self.assertEqual(code, 0, printed)

    def test_reverse_and_private_imports_fail(self):
        for source, header in [
            ("sync/core/Session.h", "sync/game/Game.h"),
            ("sync/core/Session.h", "sync/mounts/MountTypes.h"),
            ("sync/mounts/Mounts.cpp", "sync/game/Game.h"),
            ("sync/mounts/Mounts.cpp", "sync/actors/ActorStore.h"),
            ("sync/mounts/Mounts.cpp", "sync/actors/ActorPort.h"),
            ("sync/mounts/Mounts.cpp", "sync/actors/rules/Select.h"),
            ("sync/mounts/Mounts.cpp", "adapters/Mounts.h"),
            ("engine/Actor.h", "adapters/Mounts.h"),
            ("engine/Actor.h", "network/Client.h"),
        ]:
            with self.subTest(source=source, header=header):
                self.assert_forbidden(source, header)

    def test_rules_and_adapters_share_values_but_only_adapters_call_the_engine(self):
        values = '#include <mounts/MountTypes.h>\n#include <core/Values.h>\n#include <Values/GameId.h>\n'
        code, printed = strict(EncodingRules.VALUES | {
            "sync/mounts/rules/Board.cpp": values + '#include "./Seat.h"\n#include <party/rules/Payment.h>',
            "sync/mounts/rules/Seat.h": '#include "../MountTypes.h"',
            "sync/mounts/MountTypes.h": "", "sync/core/Values.h": "", "sync/party/rules/Payment.h": "",
            "adapters/Mounts.cpp": values + '#include <Actor.h>\n#include <mounts/MountPort.h>\n'
                                            '#include <mounts/MountCallbacks.h>',
            "engine/Actor.h": "", "sync/mounts/MountPort.h": "", "sync/mounts/MountCallbacks.h": "",
            "tests/fake/FakeMounts.h": "#include <mounts/MountPort.h>",
        })
        self.assertEqual(code, 0, printed)

    def test_rules_cannot_reach_implementation_even_in_their_own_feature(self):
        for header in ("sync/mounts/Mounts.h", "sync/mounts/MountStore.h", "sync/mounts/MountPort.h",
                       "sync/core/Session.h", "sync/party/Activities.h", "engine/Actor.h", "hooks/Call.h",
                       "adapters/Mounts.h", "network/Client.h", "encoding/Wire/Archive.h"):
            with self.subTest(header=header):
                self.assert_forbidden("sync/mounts/rules/Board.cpp", header)

    def test_value_headers_cannot_bring_a_store_or_port_into_a_rule(self):
        files = EncodingRules.VALUES | {
            "sync/mounts/rules/Board.cpp": '#include "../MountTypes.h"',
            "sync/mounts/MountTypes.h": '#include "SeatValues.h"',
            "sync/mounts/SeatValues.h": "#include <Values/GameId.h>",
        }
        code, printed = strict(files)
        self.assertEqual(code, 0, printed)
        for source, header in [("MountTypes.h", "MountStore.h"), ("SeatValues.h", "MountPort.h")]:
            with self.subTest(source=source):
                code, printed = strict(files | {f"sync/mounts/{source}": f'#include "{header}"',
                                                 f"sync/mounts/{header}": ""}, "--list")
                self.assertEqual(code, 1, printed)
                self.assertIn(f"sync/mounts/{source} includes sync/mounts/{header}", printed)

    def test_traversal_is_checked_from_the_file_and_the_include_roots(self):
        source = "sync/mounts/rules/Board.h"
        self.assert_forbidden(source, "sync/mounts/MountStore.h", "../MountStore.h")
        self.assert_forbidden(source, "engine/Actor.h", "../../../engine/Actor.h")
        self.assert_forbidden(source, "engine/Actor.h", "../../../../Code/engine/Actor.h")
        self.assert_forbidden(source, "sync/game/Game.h", "mounts/../game/Game.h")

    def test_adapters_cannot_reach_feature_implementations_or_decisions(self):
        for header in ("sync/mounts/Mounts.h", "sync/mounts/MountStore.h", "sync/mounts/rules/Board.h",
                       "sync/game/Game.h", "sync/core/Session.h", "hooks/Call.h", "network/Client.h"):
            with self.subTest(header=header):
                self.assert_forbidden("adapters/Mounts.cpp", header)

    def test_adapter_interfaces_cannot_expose_a_store(self):
        for name in ("InventoryPort.h", "InventoryCallbacks.h"):
            with self.subTest(name=name):
                source = f"sync/inventory/{name}"
                files = {"adapters/Inventory.cpp": f"#include <inventory/{name}>",
                         "tests/fake/Gear.h": f"#include <inventory/{name}>",
                         source: '#include "InventoryTypes.h"', "sync/inventory/InventoryTypes.h": ""}
                code, printed = strict(files)
                self.assertEqual(code, 0, printed)
                code, printed = strict(files | {source: '#include "Store.h"', "sync/inventory/Store.h": ""}, "--list")
                self.assertEqual(code, 1, printed)
                self.assertIn(f"{source} includes sync/inventory/Store.h", printed)

    def test_sync_handles_portable_records_but_file_streams_live_outside_sync(self):
        for header in ("fstream", "cstdio", "stdio.h"):
            with self.subTest(header=header):
                include = f"#include <{header}>"
                code, printed = strict({"sync/join/PortableRecord.cpp": include}, "--list")
                self.assertEqual(code, 1, printed)
                self.assertIn("sync opens files", printed)
                code, printed = strict({"plugin/Play/LocalCharacters.cpp": include})
                self.assertEqual(code, 0, printed)
        self.assertEqual(strict({"sync/join/PortableRecord.cpp": "#include <string_view>"})[0], 0)

    def test_no_source_or_precompiled_header_lives_in_the_sync_root(self):
        for path in ("sync/Game.cpp", "sync/SyncPch.h"):
            with self.subTest(path=path):
                code, printed = strict({path: ""})
                self.assertEqual(code, 1, printed)
                self.assertIn(path, printed)

    def test_tests_have_their_own_tree_and_can_use_production(self):
        code, printed = strict({"tests/unit/mounts/board_tests.cpp": "#include <mounts/Mounts.h>",
                                "sync/mounts/Mounts.h": "", "tests/games/seat_flows.cpp": ""})
        self.assertEqual(code, 0, printed)
        for path in ("sync/mounts/board_tests.cpp", "hooks/old_tests.cpp", "engine/Form_tests.cpp",
                     "adapters/Actors/seat_flows.cpp", "plugin/Play/lobby_tests.cpp"):
            with self.subTest(path=path):
                code, printed = strict({path: ""})
                self.assertEqual(code, 1, printed)
                self.assertIn(path, printed)
        self.assert_forbidden("sync/mounts/Mounts.cpp", "tests/fake/Mounts.h", "../../tests/fake/Mounts.h")
        self.assert_forbidden("plugin/Plugin.cpp", "tests/fake/Mounts.h")


class EngineUsesNothingOfOurs(unittest.TestCase):
    def test_hooks_can_use_the_engine_and_hook_support(self):
        code, printed = strict({"engine/Actor.h": ENGINE_STRUCT, "hooks/Hooks/Detour.h": "#pragma once\n",
                                "hooks/Combat/Hits.cpp": "#include <Actor.h>\n#include <Hooks/Detour.h>\n"})
        self.assertEqual(code, 0, printed)

    def test_the_engine_including_hooks_or_sync_fails(self):
        for include in ("ItemCalls.h", "combat/HitRules.h", "sync/combat/HitRules.h"):
            code, printed = strict({"engine/Actor.cpp": f"#include <{include}>\n", "hooks/ItemCalls.h": "",
                                    "sync/combat/HitRules.h": ""})
            self.assertEqual(code, 1, include)
            self.assertRegex(printed, r"1  the engine uses hooks, sync")

    def test_hooks_including_the_plugin_fails(self):
        code, printed = strict({"hooks/A.cpp": "#include <Breadcrumbs.h>\n", "plugin/Breadcrumbs.h": ""})
        self.assertEqual(code, 1)
        self.assertRegex(printed, r"1  an intercept reaches beyond the engine, the adapters and hook support")

    def test_an_engine_file_naming_a_hook_word_fails_but_engine_names_pass(self):
        code, printed = strict({"engine/A.cpp": "struct H : Hooks::Detour<1> {};\n"})
        self.assertEqual(code, 1)
        self.assertIn("engine/A.cpp: Hooks::", printed)
        code, _ = strict({"engine/B.h": "#include <Functions/World.h>\n// World::Get()\nstruct P { void* World; };\n",
                          "engine/Functions/World.h": ""})
        self.assertEqual(code, 0)

    def test_one_include_string_in_two_layers_fails(self):
        code, printed = strict({"sync/items/Rules.h": "", "hooks/items/Rules.h": ""})
        self.assertEqual(code, 1)
        self.assertIn("items/Rules.h: sync, hooks", printed)


MESSAGES = """#pragma once
#include <Wire/Message.h>
#include <Values/Inventory.h>

namespace Payloads
{
struct Drop
{
    Inventory Items;
};
} // namespace Payloads

// A guest's drop.
struct DropRequest final : MessageOf<Payloads::Drop, kDropRequest> {};
"""


class EncodingRules(unittest.TestCase):
    VALUES = {"encoding/Messages/ItemMessages.h": MESSAGES,
              "encoding/Values/Inventory.h": "#pragma once\nstruct Inventory { GameId Id; };\n",
              "encoding/Values/GameId.h": "#pragma once\nstruct GameId { int x; };\n"}

    def test_values_named_by_a_message_or_through_another_value_pass(self):
        code, _ = strict(self.VALUES)
        self.assertEqual(code, 0)

    def test_a_value_no_message_names_fails(self):
        code, printed = strict(self.VALUES | {"encoding/Values/RidePart.h": "#pragma once\nstruct RidePart {};\n"})
        self.assertEqual(code, 1)
        self.assertIn("encoding/Values/RidePart.h", printed)

    def test_encoding_including_sync_fails(self):
        code, printed = strict(self.VALUES | {"encoding/Values/GameId.h": "#include <core/World.h>\nstruct GameId {};\n",
                                              "sync/core/World.h": ""})
        self.assertEqual(code, 1)
        self.assertRegex(printed, r"1  encoding uses a layer above it")

    def test_a_struct_after_the_payloads_block_fails(self):
        late = MESSAGES + "struct Wedged { int x; };\nnamespace Payloads\n{\n} // namespace Payloads\n"
        code, printed = strict(self.VALUES | {"encoding/Messages/ItemMessages.h": late})
        self.assertEqual(code, 1)
        self.assertIn("encoding/Messages/ItemMessages.h:16", printed)


if __name__ == "__main__":
    unittest.main()
