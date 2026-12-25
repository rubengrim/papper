// Integration tests for the global configuration functions, which apply to
// every existing sink and are the defaults for sinks created later

#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "helpers/test_helpers.h"
#include "papper/filter.h"
#include "papper/json_formatter.h"
#include "papper/papper.h"

using namespace papper_test;
using papper::LogLevel;
namespace filter = papper::filter;

using Strings = std::vector<std::string>;

namespace
{

constexpr papper::Tag tag_net{ "net" };
constexpr papper::Tag tag_db{ "db" };
constexpr papper::Tag tag_ui{ "ui" };

void log_all_levels()
{
    PAPPER_TRACE("trace");
    PAPPER_DEBUG("debug");
    PAPPER_INFO("info");
    PAPPER_WARN("warn");
    PAPPER_ERROR("error");
    PAPPER_FATAL("fatal");
}

void log_tagged()
{
    PAPPER_INFO(tag_net, "net");
    PAPPER_INFO(tag_db, "db");
    PAPPER_INFO(tag_net | tag_db, "net+db");
    PAPPER_INFO(tag_ui, "ui");
    PAPPER_ERROR(tag_ui, "ui error");
    PAPPER_INFO("untagged");
}

// Restores every global setting to papper's defaults at the end of a test, so
// that global changes don't leak into later tests. Applies to all existing
// sinks too
struct GlobalConfigReset
{
    ~GlobalConfigReset()
    {
        papper::set_min_level(LogLevel::Trace);
        papper::clear_filter();
        papper::set_colors(papper::ColorConfig{});
        papper::enable_colors();
        papper::set_formatter<
            "{color:level}[{date:Ymd-} {time:HMSus}] "
            "{level:padded} {file}:{line}"
            "{tags: *} {message}{namedfields: *}{color:reset}">();
    }
};

} // namespace

TEST_SUITE("GlobalConfig")
{

    TEST_CASE("global min level applies to existing and new sinks")
    {
        GlobalConfigReset reset;

        auto existing = make_sink();
        papper::set_min_level(LogLevel::Warn);
        auto created_after = make_sink();
        papper::set_sinks(existing, created_after);

        log_all_levels();
        sync_backend();

        CHECK(existing->messages() == Strings{ "warn", "error", "fatal" });
        CHECK(created_after->messages()
              == Strings{ "warn", "error", "fatal" });

        SUBCASE("a sink can override the global level afterwards")
        {
            existing->clear();
            existing->set_min_level(LogLevel::Fatal);
            log_all_levels();
            sync_backend();
            CHECK(existing->messages() == Strings{ "fatal" });
        }
    }

    TEST_CASE("global filter applies to existing and new sinks")
    {
        GlobalConfigReset reset;

        auto existing = make_sink();
        papper::set_filter(filter::any_of(tag_db));
        auto created_after = make_sink();
        papper::set_sinks(existing, created_after);

        log_tagged();
        sync_backend();
        CHECK(existing->messages() == Strings{ "db", "net+db" });
        CHECK(created_after->messages() == Strings{ "db", "net+db" });

        SUBCASE("global filter function")
        {
            existing->clear();
            created_after->clear();
            papper::set_filter([](const papper::LogEventData& event) {
                return event.level == LogLevel::Error;
            });
            log_tagged();
            sync_backend();
            CHECK(existing->messages() == Strings{ "ui error" });
            CHECK(created_after->messages() == Strings{ "ui error" });
        }

        SUBCASE("clear_filter removes the filter everywhere")
        {
            existing->clear();
            papper::clear_filter();
            auto created_after_clear = make_sink();
            papper::set_sinks(existing, created_after_clear);
            log_tagged();
            sync_backend();
            CHECK(existing->size() == 6);
            CHECK(created_after_clear->size() == 6);
        }
    }

    TEST_CASE("global pattern applies to existing and new sinks")
    {
        GlobalConfigReset reset;

        auto existing = make_sink();
        papper::set_formatter<"global {level} {message}">();
        auto created_after = make_sink();
        papper::set_sinks(existing, created_after);

        PAPPER_INFO("x");
        sync_backend();

        CHECK(existing->formatted() == Strings{ "global INFO x" });
        CHECK(created_after->formatted() == Strings{ "global INFO x" });
    }

    TEST_CASE("a global JsonFormatter applies to existing and new sinks")
    {
        GlobalConfigReset reset;

        auto existing = make_sink();
        papper::set_formatter(papper::JsonFormatter{ { .timestamp = "",
                                                       .file = "",
                                                       .line = "",
                                                       .function = "",
                                                       .thread = "" } });
        auto created_after = make_sink();
        papper::set_sinks(existing, created_after);

        // Replacing the shared formatter of one sink doesn't affect the other
        PAPPER_INFO("x");
        existing->set_formatter<"text {message}">();
        PAPPER_INFO("y");
        sync_backend();

        CHECK(existing->formatted()
              == Strings{ R"({"level":"INFO","message":"x"})", "text y" });
        CHECK(created_after->formatted()
              == Strings{ R"({"level":"INFO","message":"x"})",
                          R"({"level":"INFO","message":"y"})" });
    }

    TEST_CASE("global color settings apply to existing and new sinks")
    {
        GlobalConfigReset reset;

        papper::set_formatter<"{color:level}{message}{color:reset}">();
        auto existing = make_sink(true);

        papper::disable_colors();
        auto created_disabled = make_sink(true);
        papper::set_sinks(existing, created_disabled);
        PAPPER_ERROR("e");
        sync_backend();
        CHECK(existing->formatted() == Strings{ "e" });
        CHECK(created_disabled->formatted() == Strings{ "e" });

        existing->clear();
        created_disabled->clear();
        papper::ColorConfig colors;
        colors.error = papper::Color{ papper::ColorCode::magenta };
        papper::set_colors(colors);
        papper::enable_colors();
        auto created_enabled = make_sink(true);
        papper::set_sinks(existing, created_disabled, created_enabled);
        PAPPER_ERROR("e");
        sync_backend();
        CHECK(existing->formatted() == Strings{ "\033[35me\033[0m" });
        CHECK(created_disabled->formatted() == Strings{ "\033[35me\033[0m" });
        CHECK(created_enabled->formatted() == Strings{ "\033[35me\033[0m" });
    }

} // TEST_SUITE("GlobalConfig")
