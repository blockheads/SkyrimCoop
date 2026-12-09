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


def strict(files):
    """check_layout --strict on a tree of files under Code/: its exit code and what it printed."""
    with tempfile.TemporaryDirectory() as directory:
        code = Path(directory)
        for name, text in files.items():
            (code / name).parent.mkdir(parents=True, exist_ok=True)
            (code / name).write_text(text)
        output = io.StringIO()
        with mock.patch.object(check_layout, "CODE", code), contextlib.redirect_stdout(output):
            return check_layout.main(["--strict"]), output.getvalue()


class EngineUsesNothingOfOurs(unittest.TestCase):
    def test_hooks_on_the_engine_and_sync_pass(self):
        code, _ = strict({"engine/Actor.h": ENGINE_STRUCT, "sync/combat/HitRules.h": "#pragma once\n",
                          "hooks/Combat/Hits.cpp": "#include <Actor.h>\n#include <combat/HitRules.h>\n"})
        self.assertEqual(code, 0)

    def test_the_engine_including_hooks_or_sync_fails(self):
        for include in ("ItemCalls.h", "combat/HitRules.h", "sync/combat/HitRules.h"):
            code, printed = strict({"engine/Actor.cpp": f"#include <{include}>\n", "hooks/ItemCalls.h": "",
                                    "sync/combat/HitRules.h": ""})
            self.assertEqual(code, 1, include)
            self.assertRegex(printed, r"1  the engine uses hooks, sync")

    def test_hooks_including_the_plugin_fails(self):
        code, printed = strict({"hooks/A.cpp": "#include <Breadcrumbs.h>\n", "plugin/Breadcrumbs.h": ""})
        self.assertEqual(code, 1)
        self.assertRegex(printed, r"1  hooks use the plugin or the harness")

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
