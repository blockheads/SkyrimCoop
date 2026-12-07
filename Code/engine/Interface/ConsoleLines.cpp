#include <Interface/ConsoleLines.h>

#include <VersionDb.h>

#include <cstddef>
#include <cstdint>

struct Script;

void ConsoleLines::Execute(const char* acpLine) noexcept
{
    using TExecuteCommand = void(const char*);
    POINTER_SKYRIMSE(TExecuteCommand, s_executeCommand, 442672); // Console::ExecuteCommand
    s_executeCommand.Get()(acpLine);
}

void ConsoleLines::Run(const char* acpLine, TESObjectREFR* apTarget) noexcept
{
    // A queued line is a Script built in place (441580, no form id), given its text (21883), compiled and run by
    // CompileAndRun_Impl as the console (name 1), then destroyed (441581: frees text and bytecode).
    using TConstruct = Script*(void*);
    using TSetText = void(Script*, const char*);
    using TCompileAndRun = void(Script*, void* apCompiler, uint32_t aName, TESObjectREFR*);
    using TDestroy = void(Script*);
    POINTER_SKYRIMSE(TConstruct, s_construct, 441580);
    POINTER_SKYRIMSE(TSetText, s_setText, 21883);
    POINTER_SKYRIMSE(TCompileAndRun, s_compileAndRun, 441582);
    POINTER_SKYRIMSE(TDestroy, s_destroy, 441581);
    alignas(16) std::byte storage[0x80];
    uint8_t compiler{}; // ScriptCompiler: no state (CommonLibSSE-NG Script::CompileAndRun passes a local one)
    Script* pScript = s_construct.Get()(storage);
    s_setText.Get()(pScript, acpLine);
    s_compileAndRun.Get()(pScript, &compiler, 1, apTarget);
    s_destroy.Get()(pScript);
}
