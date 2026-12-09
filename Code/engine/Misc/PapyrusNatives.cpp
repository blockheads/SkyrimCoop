#include <Misc/PapyrusNatives.h>

#include <EngineNames.h>

#include <mutex>
#include <sstream>
#include <unordered_map>

namespace
{
std::mutex s_lock;
std::unordered_map<std::string, void*> s_functions; // by NameKey("Namespace::Name")
} // namespace

namespace PapyrusNatives
{
void Add(const std::string& acNamespace, const std::string& acFunction, void* apFunction) noexcept
{
    std::scoped_lock _{s_lock};
    s_functions[NameKey(acNamespace + "::" + acFunction)] = apFunction;
}

const void* Get(const std::string& acNamespace, const std::string& acFunction) noexcept
{
    std::scoped_lock _{s_lock};
    const auto itor = s_functions.find(NameKey(acNamespace + "::" + acFunction));
    return itor != s_functions.end() ? itor->second : nullptr;
}

std::string Lines() noexcept
{
    std::ostringstream lines;
    std::scoped_lock _{s_lock};
    for (const auto& [cKey, cpFunction] : s_functions)
        lines << cKey.c_str() << ' ' << std::hex << reinterpret_cast<uintptr_t>(cpFunction) << '\n';
    return lines.str();
}

size_t AddLines(const std::string& acLines) noexcept
{
    std::istringstream lines(acLines);
    std::string key;
    uintptr_t address = 0;
    std::scoped_lock _{s_lock};
    while (lines >> key >> std::hex >> address)
        s_functions[NameKey(key)] = reinterpret_cast<void*>(address);
    return s_functions.size();
}
} // namespace PapyrusNatives
