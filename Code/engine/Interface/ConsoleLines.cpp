#include <Interface/ConsoleLines.h>

#include <VersionDb.h>
#include <Functions/Core.h>

void ConsoleLines::Execute(const char* acpLine) noexcept
{
    ENGINE_FUNCTION(s_executeCommand, 442672); // Console::ExecuteCommand
    s_executeCommand.Get()(acpLine);
}
