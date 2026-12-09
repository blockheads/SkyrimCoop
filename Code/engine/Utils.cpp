#include <Utils.h>
#include <Actor.h>
#include <VersionDb.h>
#include <Functions/Core.h>

namespace Utils
{

void ShowHudMessage(const std::string& acMessage, bool aCancelIfQueued)
{
    ENGINE_FUNCTION(s_showHudMessage, 52933);
    s_showHudMessage(acMessage.c_str(), nullptr, aCancelIfQueued);
}

} // namespace Utils
