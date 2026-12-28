#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "papper/diagnostics.h"

using papper::diagnostics::DiagnosticHandler;
using papper::diagnostics::DiagnosticLevel;
namespace diagnostics = papper::detail::diagnostics;

namespace
{

struct Captured
{
    DiagnosticLevel level;
    std::string message;
};

std::vector<Captured> captured;

void capture_handler(DiagnosticLevel level, const char* msg) noexcept
{
    captured.push_back({ level, msg });
}

// Installs the capturing handler for the duration of a test and restores the
// previous handler afterwards
struct ScopedCapture
{
    ScopedCapture() : previous{ diagnostics::diagnostic_handler.load() }
    {
        captured.clear();
        diagnostics::diagnostic_handler.store(capture_handler);
    }

    ~ScopedCapture()
    {
        diagnostics::diagnostic_handler.store(previous);
        captured.clear();
    }

    DiagnosticHandler previous;
};

} // namespace

TEST_SUITE("Diagnostics")
{

    TEST_CASE("the default handler is installed")
    {
        CHECK(diagnostics::diagnostic_handler.load()
              == &diagnostics::default_diagnostic_handler);
    }

    TEST_CASE("report forwards level and formatted message to the handler")
    {
        ScopedCapture capture;

        diagnostics::report(DiagnosticLevel::Warning, "plain message");
        diagnostics::report(DiagnosticLevel::Error,
                            "value %d, string %s, size %zu",
                            42,
                            "abc",
                            (size_t)7);

        REQUIRE(captured.size() == 2);
        CHECK(captured[0].level == DiagnosticLevel::Warning);
        CHECK(captured[0].message == "plain message");
        CHECK(captured[1].level == DiagnosticLevel::Error);
        CHECK(captured[1].message == "value 42, string abc, size 7");
    }

    TEST_CASE("long messages are truncated instead of overflowing")
    {
        ScopedCapture capture;

        const std::string long_str(2000, 'x');
        diagnostics::report(DiagnosticLevel::Warning, "%s", long_str.c_str());

        REQUIRE(captured.size() == 1);
        CHECK(captured[0].message.size() == 511);
        CHECK(captured[0].message == std::string(511, 'x'));
    }

    TEST_CASE("a null handler silences diagnostics")
    {
        ScopedCapture capture;
        diagnostics::diagnostic_handler.store(nullptr);

        // Must not crash
        diagnostics::report(DiagnosticLevel::Error, "nobody hears this");
        CHECK(captured.empty());
    }

} // TEST_SUITE("Diagnostics")
