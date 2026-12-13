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
        m_path = {aSection.lineInfo.file, aSection.lineInfo.line};
        m_visited.insert(m_path);
        m_checked = false;
    }

    void assertionStarting(const Catch::AssertionInfo& aInfo) override
    {
        ConsoleReporter::assertionStarting(aInfo);
        m_checked = true;
    }

    void sectionEnded(const Catch::SectionStats& aSection) override
    {
        // Each run of a case includes the shared assertions after its chosen SECTION.
        if (m_sectionStack.size() == 1 && (!m_checked || !aSection.assertions.total()))
            m_unchecked.insert(m_path);
        ConsoleReporter::sectionEnded(aSection);
    }

    void testRunEnded(const Catch::TestRunStats& aRun) override
    {
        ConsoleReporter::testRunEnded(aRun);
        const auto& totals = aRun.totals;
        // The network logger shares stdout on Windows. Emit complete records once the fixtures are gone.
        for (const auto& [file, line] : m_unchecked)
            stream << file << ':' << line << ": error: test path completed without an assertion\n";
        if (!totals.testCases.failed && m_unchecked.empty())
            for (const auto& [file, line] : m_visited)
                stream << "Visited " << file << ':' << line << '\n';
        stream << "Gate " << aRun.runInfo.name << " cases=" << totals.testCases.total()
               << " assertions=" << totals.assertions.total()
               << " failed=" << totals.testCases.failed + m_unchecked.size() << '\n';
    }

  private:
    using Site = std::pair<std::string_view, size_t>;
    Site m_path{};
    bool m_checked{};
    std::set<Site> m_visited, m_unchecked;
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
