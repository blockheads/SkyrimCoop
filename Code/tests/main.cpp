#define CATCH_CONFIG_RUNNER
#include <catch2/catch.hpp>
#include <ostream>
#include <set>
#include <string_view>
#include <utility>

#ifdef _WIN32
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <windows.h>
#endif

namespace
{
// Only the gate selects this reporter. Count completed cases, independent of Catch's console wording.
struct GateReporter final : Catch::ConsoleReporter
{
    using ConsoleReporter::ConsoleReporter;

    // Catch starts the test case itself as a section, then visits its selected path.
    void sectionStarting(const Catch::SectionInfo& aSection) override
    {
        ConsoleReporter::sectionStarting(aSection);
        m_visited.emplace(aSection.lineInfo.file, aSection.lineInfo.line);
    }

    void testRunEnded(const Catch::TestRunStats& aRun) override
    {
        ConsoleReporter::testRunEnded(aRun);
        const auto& totals = aRun.totals;
        // The network logger shares stdout on Windows. Emit complete records once the fixtures are gone.
        if (!totals.testCases.failed)
            for (const auto& [file, line] : m_visited)
                stream << "Visited " << file << ':' << line << '\n';
        stream << "Gate " << aRun.runInfo.name << " cases=" << totals.testCases.total()
               << " assertions=" << totals.assertions.total() << " failed=" << totals.testCases.failed << '\n';
    }

  private:
    std::set<std::pair<std::string_view, size_t>> m_visited;
};
CATCH_REGISTER_REPORTER("coop", GateReporter)

#ifdef _WIN32
// Stop at a frame without unwind data, as in docs/re/systems/stack-walk.md.
void PrintStack() noexcept
{
    CONTEXT context{};
    RtlCaptureContext(&context);
    __try
    {
        for (unsigned frame = 0; frame < 32 && context.Rip; ++frame)
        {
            DWORD64 base{};
            auto* entry = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
            std::fprintf(stderr, "  #%02u 0x%llx", frame, context.Rip);
            if (!entry)
            {
                std::fprintf(stderr, " (no unwind data)\n");
                break;
            }
            char module[MAX_PATH]{};
            GetModuleFileNameA(reinterpret_cast<HMODULE>(base), module, MAX_PATH);
            std::fprintf(stderr, " %s+0x%llx\n", module, context.Rip - base);
            void* handler{};
            DWORD64 stack{};
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, entry, &context, &handler, &stack, nullptr);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        std::fprintf(stderr, "  stack walk interrupted\n");
    }
}

void InvalidParameter(const wchar_t* apExpression, const wchar_t* apFunction, const wchar_t* apFile, unsigned aLine,
                      uintptr_t aReserved)
{
    static std::atomic_flag reporting;
    if (!reporting.test_and_set())
    {
        // The release CRT may supply null for all three strings.
        std::fprintf(stderr, "CRT invalid parameter in %ls at %ls:%u (%ls)\n", apFunction ? apFunction : L"?",
                     apFile ? apFile : L"?", aLine, apExpression ? apExpression : L"?");
        PrintStack();
        std::fflush(stderr);
    }
    _invoke_watson(apExpression, apFunction, apFile, aLine, aReserved);
}
#endif
} // namespace

int main(int argc, char* argv[])
{
#ifdef _WIN32
    _set_invalid_parameter_handler(InvalidParameter);
#endif
    return Catch::Session().run(argc, argv);
}
