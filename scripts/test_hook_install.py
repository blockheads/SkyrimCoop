"""Source-order checks only. These never install a detour or exercise a MinHook failure."""
import unittest
from pathlib import Path

CODE = Path(__file__).resolve().parent.parent / "Code"


class HookInstall(unittest.TestCase):
    def test_failed_enable_restores_the_callable_before_removing_its_trampoline(self):
        hooks = (CODE / "hooks/Hooks/FunctionHook.cpp").read_text()
        install = hooks.partition("MH_STATUS CreateAndEnable(")[2].partition("\n        }")[0]
        # Only a successful create owns the target. Both startup paths and optional probes use it.
        self.assertEqual(hooks.count("MH_CreateHook("), 1)
        self.assertEqual(install.count("MH_EnableHook("), 1)
        self.assertLess(install.index("if (created != MH_OK)"), install.index("MH_EnableHook("))
        self.assertLess(install.index("*appOriginal = apTarget;"), install.index("MH_RemoveHook("))

    def test_live_workers_have_unlock_observers_before_acquisitions_are_recorded(self):
        hooks = (CODE / "hooks/BSCore/LockOrder.cpp").read_text()
        for mode in ("Read", "Write"):
            self.assertLess(hooks.index(f"Hooks::Install<UnlockFor{mode}>();"),
                            hooks.index(f"Hooks::Install<LockFor{mode}>();"))

    def test_old_workers_keep_the_code_and_slots_for_their_last_native_call(self):
        hooks = (CODE / "hooks/Hooks/FunctionHook.cpp").read_text()
        unload = (CODE / "harness/HotReload/PluginUnload.cpp").read_text()
        block = hooks.partition("MH_DisableHook(MH_ALL_HOOKS)")[2].partition("\n    }")[0]
        self.assertTrue(block)
        self.assertIn("DisableForReload()", unload)
        for release in ("MH_RemoveHook", "MH_Uninitialize", "FreeStubs", ".clear()"):
            self.assertNotIn(release, block)

    def test_failed_disable_preserves_the_client_and_refuses_the_replacement(self):
        unload = (CODE / "harness/HotReload/PluginUnload.cpp").read_text()
        block = unload.split("DisableForReload()", 1)[1]
        self.assertLess(block.index("return false;"), block.index("TestHarness::Shutdown();"))
        self.assertLess(block.index("return false;"), block.index("g_plugin.reset();"))
        loader = (CODE / "hotreload/Loader.cpp").read_text()
        swap = loader.split("void Reload()", 1)[1].split("s_client = std::exchange", 1)[0]
        self.assertLess(swap.index("if (!s_client.TryUnload(detached))"), swap.rindex("RefuseReload();"))
        self.assertLess(swap.rindex("RefuseReload();"), swap.index("MH_RemoveHook("))
        self.assertNotIn("++s_generation", swap)

    def test_late_worker_logging_keeps_a_valid_default_logger(self):
        unload = (CODE / "harness/HotReload/PluginUnload.cpp").read_text()
        self.assertNotIn("spdlog::shutdown()", unload)
        self.assertLess(unload.index("g_plugin.reset();"), unload.index("set_sinks({})"))

    def test_hook_budget_precedes_departure_and_a_partial_start_is_visible(self):
        loader = (CODE / "hotreload/Loader.cpp").read_text().split("void Reload()", 1)[1]
        self.assertLess(loader.index("EnoughForSwap()"), loader.index("s_client.PrepareUnload()"))
        self.assertLess(loader.index("s_client.MissingHooks()"), loader.index("Reloaded:"))
        hooks = (CODE / "hooks/Hooks/FunctionHook.cpp").read_text()
        self.assertIn("created == MH_ERROR_MEMORY_ALLOC && ReleaseHookSpace()", hooks)
        session = (CODE / "plugin/Play/Online.cpp").read_text().partition("SessionProblem() noexcept")[2]
        self.assertIn("MissingHooks()", session.partition("\n}")[0])

    def test_gameplay_hooks_claim_their_targets_before_optional_probes(self):
        plugin = (CODE / "plugin/Plugin.cpp").read_text()
        install = plugin.partition("void Plugin::InstallHooks()")[2].partition("\n}")[0]
        # RunAll only queues detours. AddProbe claims its target immediately.
        self.assertIn("HOOK_COMMIT;", install)
        self.assertLess(install.index("Hooks::Initializer::RunAll();"), install.index("HOOK_COMMIT;"))
        self.assertLess(install.index("HOOK_COMMIT;"), install.index("InstallProbes();"))

    def test_remove_from_changes_reports_nowhere_removals_past_skipped_event(self):
        # 16059 skips SendRemovedToNowhereEvents (16065) at 0x14023094f for untouched base-container items.
        holders = (CODE / "hooks/Intercepts/Holders.cpp").read_text()
        block = holders.partition("struct RemoveFromChanges : Detour<16059>")[2].partition("\n};")[0]
        self.assertIn("RunItemRemoval(", block)
        self.assertIn("&ReportRemoved", block)
        self.assertIn("s_callbacks.removed(", holders)
        items = (CODE / "plugin/Play/ItemInput.cpp").read_text()
        self.assertIn(".removed =", items)


if __name__ == "__main__":
    unittest.main()
