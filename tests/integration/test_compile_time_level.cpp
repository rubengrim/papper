// Integration tests for compile time level filtering with PAPPER_MIN_LEVEL

#include <doctest/doctest.h>

// Must be defined before papper is included
#define PAPPER_MIN_LEVEL PAPPER_LEVEL_WARN

#include "helpers/test_helpers.h"
#include "papper/papper.h"

using namespace papper_test;
using papper::LogLevel;

namespace
{

constexpr papper::Tag tag{ "tag" };

int evaluations = 0;

int side_effect()
{
    return ++evaluations;
}

} // namespace

TEST_SUITE("CompileTimeLevel")
{

TEST_CASE("macros below PAPPER_MIN_LEVEL are compiled out")
{
    auto sink = make_only_sink();

    PAPPER_TRACE("trace");
    PAPPER_DEBUG("debug {}", 1);
    PAPPER_INFO(tag, "info {}", 2);
    PAPPER_TRACE_B("trace");
    PAPPER_DEBUG_B("debug {}", 1);
    PAPPER_INFO_B(tag, "info {}", 2);

    PAPPER_WARN("warn");
    PAPPER_ERROR("error {}", 1);
    PAPPER_FATAL(tag, "fatal {}", 2);
    PAPPER_WARN_B("warn");
    PAPPER_ERROR_B("error {}", 1);
    PAPPER_FATAL_B(tag, "fatal {}", 2);
    sync_backend();

    CHECK(sink->messages()
          == std::vector<std::string>{
              "warn", "error 1", "fatal 2", "warn", "error 1", "fatal 2" });
}

TEST_CASE("arguments of compiled out macros are not evaluated")
{
    auto sink = make_only_sink();
    evaluations = 0;

    PAPPER_DEBUG("{}", side_effect());
    PAPPER_INFO_B("{}", side_effect());
    CHECK(evaluations == 0);

    PAPPER_WARN("{}", side_effect());
    CHECK(evaluations == 1);
    sync_backend();
    CHECK(sink->messages() == std::vector<std::string>{ "1" });
}

TEST_CASE("runtime min level still applies to the remaining levels")
{
    auto sink = make_only_sink();
    sink->set_min_level(LogLevel::Error);

    PAPPER_WARN("warn");
    PAPPER_ERROR("error");
    sync_backend();

    CHECK(sink->messages() == std::vector<std::string>{ "error" });
}

} // TEST_SUITE("CompileTimeLevel")
