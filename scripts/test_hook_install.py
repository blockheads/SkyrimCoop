"""Guard the order of native hook operations in the Windows plugin sources."""
import unittest
from pathlib import Path

CODE = Path(__file__).resolve().parent.parent / "Code"


class HookInstall(unittest.TestCase):
    def test_failed_enable_restores_the_callable_before_removing_its_trampoline(self):
        hooks = (CODE / "hooks/Hooks/FunctionHook.cpp").read_text()
        install = hooks.partition("void FunctionHookManager::InstallDelayedHooks()")[2].partition("\n    }")[0]
        failure = install.partition("if (cEnabled != MH_OK)")[2].partition("continue;")[0]
        # A failed create can mean another detour owns the target. Only undo a successful create.
        self.assertRegex(failure, r"if \(cCreated == MH_OK\)\s*\{[^{}]*"
                                  r"\*hook\.m_ppDetourFunction = hook\.m_pSystemFunction;[^{}]*"
                                  r"MH_RemoveHook\(hook\.m_pSystemFunction\);")
        self.assertIn("hook.m_ppDetourFunction = nullptr;", failure)
        self.assertNotIn("m_installedHooks", failure)

    def test_gameplay_hooks_claim_their_targets_before_optional_probes(self):
        plugin = (CODE / "plugin/Plugin.cpp").read_text()
        install = plugin.partition("void Plugin::InstallHooks()")[2].partition("\n}")[0]
        # RunAll only queues detours. AddProbe claims its target immediately.
        self.assertIn("HOOK_COMMIT;", install)
        self.assertLess(install.index("Hooks::Initializer::RunAll();"), install.index("HOOK_COMMIT;"))
        self.assertLess(install.index("HOOK_COMMIT;"), install.index("InstallProbes();"))


if __name__ == "__main__":
    unittest.main()
