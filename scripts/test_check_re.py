"""scripts/check_re.py: added notes and journal rows name real IDs at their RVAs; systems docs use names, not sub_."""
import sys
import tempfile
import unittest
from unittest import mock
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parent / "re")]
import check_re  # noqa: E402
import journal  # noqa: E402

class ReferenceScan(unittest.TestCase):
    def test_hooks_include_scoped_detours_named_sites_and_typed_instantiations(self):
        import build_re_data
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            code = root / "Code"
            (code / "engine").mkdir(parents=True)
            (code / "engine/RuntimeVersion.h").write_text(
                "inline constexpr uint32_t SleepWaitOk = Version == std::array{1, 7, 104, 0} ? 524025 : 0;")
            (code / "hooks.cpp").write_text(
                "struct FinishAliases : Detour<12728> {};\n"
                "struct RemoveAlias : Hooks::Detour<12047> {}; // Install<Old<12>>();\n"
                "struct Confirm : Detour<SkyrimRuntime::SleepWaitOk> {};\n"
                "Install<EquipmentTask<38928, MagicEquipData>>();\n"
                "Hooks::Install<Axis<22053>>();\n"
                "InstallCall<82256>(51668, SkyrimRuntime::CompassCall, s_compass, &Compass);\n"
                "Engine::CallReturn(43830, offset, 13723); // Engine::CallReturn(33, offset, 6)\n"
                "Engine::VirtualReturn(36775, offset, instruction);\n")
            with mock.patch.multiple(build_re_data, ROOT=root, SOURCES=[code], EXE_VERSION="1.7.104.0"):
                sites = build_re_data.scan_our_code()
            for caller in (43830, 36775):
                site, = sites.pop(caller)
                self.assertEqual((site["kind"], site["type"]), ("data", "return site"))
            self.assertEqual({address: rows[0]["hook"] for address, rows in sites.items()},
                             {12728: "FinishAliases", 12047: "RemoveAlias", 524025: "Confirm",
                              38928: "EquipmentTask", 22053: "Axis", 82256: "Compass"})


LIBRARY = {"1.7.104": {37507: 0x689370}}
NOTES = "docs/re/ida_notes_1.7.104.tsv"
JOURNAL = "docs/re/journal/1.7.104/agent-x.tsv"


class Problems(unittest.TestCase):
    def check(self, path, *lines, libraries=LIBRARY):
        return check_re.problems({path: list(lines)}, libraries)

    def test_a_good_note_and_journal_row_pass(self):
        self.assertEqual(self.check(NOTES, "id\trva\tname\tcomment", "37507\t0x689370\tActor::Move\tsteps"), [])
        row = '2026-11-05T10:00:00Z\tname\t37507\t0x689370\t{"addr": "0x140689370", "name": "Actor::Move"}'
        self.assertEqual(self.check(JOURNAL, "time\top\tid\trva\titem", row), [])

    def test_a_row_without_a_valid_id_fails(self):
        self.assertIn("not a number", self.check(NOTES, "\t0x689370\tActor::Move\tsteps")[0])
        self.assertIn("not in the Address Library", self.check(NOTES, "99999999\t0x689370\tX\t")[0])
        self.assertIn("is at 0x689370, not 0x689371", self.check(NOTES, "37507\t0x689371\tX\t")[0])
        self.assertIn("is at", self.check(JOURNAL, '2026\tcomment\t37507\t0x1\t{}')[0])

    def test_journal_rows_without_an_id_pass(self):
        self.assertEqual(self.check(JOURNAL, '2026\tdecl\t\t\t{"decl": "struct A;"}'), [])

    def test_ids_go_unchecked_without_the_library(self):
        self.assertEqual(self.check(NOTES, "99999999\t0x1\tX\t", libraries={"1.7.104": None}), [])

    def test_auto_names_fail_in_notes_and_systems_docs_not_elsewhere(self):
        found = self.check("docs/re/systems/actor-movement.md", "stored in the process (sub_1407023E0)")
        self.assertIn("sub_1407023E0 is IDA's auto name", found[0])
        self.assertEqual(self.check("docs/re/systems/a.md", "Actor::Move (37507), substate_1"), [])
        self.assertEqual(self.check("docs/bugs.md", "sub_1407023E0"), [])
        self.assertEqual(self.check(JOURNAL, '2026\tread\t37507\t0x689370\t{"name": "sub_140689370"}'), [])

    def test_pr_18s_notes(self):
        """The furniture fix's actual additions: the IDs hold up, the auto name in a comment is caught."""
        rows = ["37507\t0x689370\tActor::Move\tvfunc 0xC8", "37996\t0x6b1ab0\tBSTEventSink::Handle\t"
                "stored in the process (sub_1407023E0) for ApplyMovement"]
        found = self.check(NOTES, *rows, libraries={"1.7.104": {37507: 0x689370, 37996: 0x6b1ab0}})
        self.assertEqual(len(found), 1)
        self.assertIn("sub_1407023E0", found[0])


class EngineFunctions(unittest.TestCase):
    TABLE = "Code/engine/Functions/Actor.h"

    @staticmethod
    def use(path, kind="call", line=1):
        return {"file": path, "kind": kind, "line": line, "type": "void(Actor*)", "var": "", "hook": None}

    def problems(self, uses, texts=None):
        return check_re.engine_function_problems(uses, texts or {})

    def test_a_signature_called_or_hooked_holds_up(self):
        uses = {37612: [self.use(self.TABLE, "signature"), self.use("Code/engine/AI/AIProcess.cpp")],
                37537: [self.use(self.TABLE, "signature", 2), self.use("Code/hooks/ActorHooks/Combat.cpp", "hook")]}
        self.assertEqual(self.problems(uses), [])

    def test_a_signature_outside_the_table_fails(self):
        found = self.problems({37612: [self.use("Code/engine/Actor.cpp", "signature"), self.use("Code/engine/Actor.cpp")]})
        self.assertEqual(len(found), 1)
        self.assertIn("outside Code/engine/Functions/", found[0])

    def test_an_id_typed_twice_fails(self):
        found = self.problems({37612: [self.use(self.TABLE, "signature"), self.use("Code/engine/Functions/AI.h", "signature"),
                                       self.use("Code/engine/Actor.cpp")]})
        self.assertEqual(len(found), 1)
        self.assertIn("more than once", found[0])

    def test_an_unused_signature_fails(self):
        found = self.problems({37612: [self.use(self.TABLE, "signature")]})
        self.assertEqual(len(found), 1)
        self.assertIn("neither called nor hooked", found[0])

    def test_hooks_typed_apart_from_the_table_fail(self):
        texts = {"Code/engine/A.cpp": "Hooks::Trampoline<void(Actor*)> RealA;\n"
                                      "Hooks::Trampoline<Engine::SignatureOf<24011>> RealShared;\n"
                                      "    MH_CreateHook(update.GetPtr(), &Hook, &Real);\n"
                                      "    AddChained(Hooks::FunctionHook(slot, hook));\n"
                                      "    // Hooks::Trampoline<void()> in a comment\n",
                 "Code/hooks/Hooks/FunctionHook.h": "struct Trampoline; Hooks::Trampoline<Ret(Args...)> x; FunctionHook(\n",
                 "Code/hotreload/Loader.cpp": "MH_CreateHook(main.GetPtr(), &Hook, &Real);\n"}
        found = self.problems({}, texts)
        self.assertEqual([each.split(": ")[0] for each in found], ["Code/engine/A.cpp:1", "Code/engine/A.cpp:3",
                                                                   "Code/engine/A.cpp:4"])


class Prototypes(unittest.TestCase):
    @staticmethod
    def problems(ours, ida):
        uses = {37612: [{"file": "Code/engine/Functions/Actor.h", "line": 3, "kind": "signature", "type": ours}]}
        return check_re.prototype_problems(uses, {37612: ida})

    def test_matching_registers_hold_up(self):
        self.assertEqual(self.problems("void(Actor*, float, bool)", "void __fastcall f(__int64 a, float b, char c)"), [])

    def test_a_pointer_IDA_calls_int64_holds_up(self):
        self.assertEqual(self.problems("TESForm*(Actor*, uint32_t&)", "__int64 __fastcall f(__int64 a, unsigned int *b)"), [])

    def test_a_missing_parameter_is_reported(self):
        found = self.problems("void(Actor*)", "void __fastcall Actor__SetLifeState(__int64 a, unsigned int s)")
        self.assertEqual(len(found), 1)
        self.assertIn("Actor.h:3: ENGINE_SIGNATURE(37612) 1 parameters, IDA's type 2", found[0])

    def test_a_float_passed_as_an_integer_is_reported(self):
        self.assertIn("float", self.problems("void(Actor*, uint32_t)", "void __fastcall f(__int64 a, float b)")[0])

    def test_a_float_return_is_compared(self):
        self.assertEqual(len(self.problems("uint32_t(Actor*)", "float __fastcall f(__int64 a)")), 1)
        self.assertEqual(len(self.problems("float(Actor*)", "__int64 __fastcall f(__int64 a)")), 1)
        self.assertEqual(self.problems("float(Actor*)", "float __fastcall f(__int64 a)"), [])

    def test_a_float_pointer_is_not_a_float(self):
        self.assertEqual(self.problems("void(float*)", "void __fastcall f(float *a)"), [])

    def test_template_and_function_type_commas_do_not_split(self):
        self.assertEqual(check_re.prototype_of("void(Map<int, int>*, void(*)(int, int))"), ("i", ["i", "i"]))

    def test_variadic_and_unknown_ids_are_skipped(self):
        self.assertEqual(self.problems("void(Actor*)", "void __fastcall f(__int64 a, ...)"), [])
        self.assertEqual(check_re.prototype_problems({}, {1: "void __fastcall f(float a)"}), [])


class ReferenceData(unittest.TestCase):
    def test_journal_names_and_comments_reach_the_engine_reference(self):
        import build_re_data
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            journal.append(journal.file_for(root, "1.7.104", "agent/x"), [
                journal.Row("2026-11-05T10:00:00Z", "name", 37507, 0x689370, {"name": "Actor::Move"}),
                journal.Row("2026-11-05T10:01:00Z", "comment", 37507, 0x689370, {"comment": "old"}),
                journal.Row("2026-11-05T10:02:00Z", "comment", 37507, 0x689370, {"comment": "Steps:\tthen\nplaces\n[re]\nx"}),
                journal.Row("2026-11-05T10:03:00Z", "read", 37996, 0x6b1ab0, {"name": "sub_1406B1AB0"})])
            saved = build_re_data.ROOT, build_re_data.IDA_NOTES, build_re_data.TARGET_NOTES, build_re_data.EXE_VERSION
            try:
                build_re_data.ROOT, build_re_data.EXE_VERSION = root, "1.7.104.0"
                build_re_data.IDA_NOTES = build_re_data.TARGET_NOTES = root / "none.tsv"
                notes = build_re_data.load_ida_notes()
            finally:
                build_re_data.ROOT, build_re_data.IDA_NOTES, build_re_data.TARGET_NOTES, build_re_data.EXE_VERSION = saved
        self.assertEqual(notes, {37507: ("Actor::Move", "Steps: then / places")})


if __name__ == "__main__":
    unittest.main()
