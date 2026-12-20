// Second translation unit of the compile time level tests, with a
// PAPPER_MIN_LEVEL above every level so that all macros are compiled out

#include <doctest/doctest.h>

// Higher than PAPPER_LEVEL_FATAL: nothing is logged
#define PAPPER_MIN_LEVEL 6

#include "helpers/test_helpers.h"
#include "papper/papper.h"

using namespace papper_test;

namespace
{

[[maybe_unused]] constexpr papper::Tag tag{ "tag" };

int evaluations = 0;

[[maybe_unused]] int side_effect()
{
    return ++evaluations;
}

} // namespace

TEST_SUITE("CompileTimeLevelOff")
{

TEST_CASE("every macro, including fatal, can be compiled out")
{
    auto sink = make_only_sink();
    evaluations = 0;

    PAPPER_TRACE("trace {}", side_effect());
    PAPPER_DEBUG("debug {}", side_effect());
    PAPPER_INFO(tag, "info {}", side_effect());
    PAPPER_WARN("warn {}", side_effect());
    PAPPER_ERROR("error {}", side_effect());
    PAPPER_FATAL("fatal {}", side_effect());
    PAPPER_TRACE_B("trace");
    PAPPER_DEBUG_B("debug");
    PAPPER_INFO_B("info");
    PAPPER_WARN_B("warn");
    PAPPER_ERROR_B("error");
    PAPPER_FATAL_B(tag, "fatal {}", side_effect());

    // Compiled out macros are still usable as single statements
    if (evaluations == 0)
        PAPPER_FATAL("then");
    else
        PAPPER_FATAL("else");

    sync_backend();
    CHECK(evaluations == 0);
    CHECK(sink->size() == 0);
}

} // TEST_SUITE("CompileTimeLevelOff")
