#pragma once

#include <string>
#include <string_view>
#include <utility>

namespace Coop
{
// 56206 (PlayAnimationAndWait) is latent: ReturnFromLatent (104807) can pop and free the
// stack frame holding apName before Real returns. Copy the name before running the engine call.
template <class Text, class Run, class Report>
bool RunScriptAnimation(const Text* apName, Run&& aRun, Report&& aReport)
{
    std::string name;
    if (apName)
        if (const char* text = apName->AsAscii(); text && *text)
            name = text;
    const bool result = std::forward<Run>(aRun)();
    if (result && !name.empty())
        std::forward<Report>(aReport)(std::string_view(name));
    return result;
}
} // namespace Coop
