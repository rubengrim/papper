// Integration tests for per sink configuration: levels, filters, patterns and
// colors. The global versions are tested in test_global_config.cpp

#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "helpers/test_helpers.h"
#include "papper/filter.h"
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

} // namespace

TEST_SUITE("Config")
{

    TEST_CASE("per sink min level")
    {
        auto sink = make_only_sink();

        const std::pair<LogLevel, Strings> cases[] = {
            { LogLevel::Trace,
              { "trace", "debug", "info", "warn", "error", "fatal" } },
            { LogLevel::Debug, { "debug", "info", "warn", "error", "fatal" } },
            { LogLevel::Info, { "info", "warn", "error", "fatal" } },
            { LogLevel::Warn, { "warn", "error", "fatal" } },
            { LogLevel::Error, { "error", "fatal" } },
            { LogLevel::Fatal, { "fatal" } },
        };

        for (const auto& [level, expected] : cases)
        {
            CAPTURE(level);
            sink->clear();
            sink->set_min_level(level);
            log_all_levels();
            sync_backend();
            CHECK(sink->messages() == expected);
        }
    }

    TEST_CASE("min level is independent per sink")
    {
        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        a->set_min_level(LogLevel::Error);
        b->set_min_level(LogLevel::Debug);

        log_all_levels();
        sync_backend();

        CHECK(a->messages() == Strings{ "error", "fatal" });
        CHECK(b->messages()
              == Strings{ "debug", "info", "warn", "error", "fatal" });
    }

    TEST_CASE("per sink filter expressions")
    {
        auto sink = make_only_sink();

        struct Case
        {
            const char* name;
            std::function<void()> set;
            Strings expected;
        };

        const Case cases[] = {
            { "any_of",
              [&] { sink->set_filter(filter::any_of(tag_net, tag_ui)); },
              { "net", "net+db", "ui", "ui error" } },
            { "all_of",
              [&] { sink->set_filter(filter::all_of(tag_net, tag_db)); },
              { "net+db" } },
            { "none_of",
              [&] { sink->set_filter(filter::none_of(tag_net, tag_ui)); },
              { "db", "untagged" } },
            { "level",
              [&] { sink->set_filter(filter::level_min(LogLevel::Error)); },
              { "ui error" } },
            { "and",
              [&] {
                  sink->set_filter(filter::any_of(tag_ui)
                                   && filter::level_max(LogLevel::Info));
              },
              { "ui" } },
            { "or",
              [&] {
                  sink->set_filter(filter::any_of(tag_db)
                                   || filter::level_equal(LogLevel::Error));
              },
              { "db", "net+db", "ui error" } },
            { "not",
              [&] { sink->set_filter(!filter::any_of(tag_net)); },
              { "db", "ui", "ui error", "untagged" } },
            { "accept_all",
              [&] { sink->set_filter(filter::accept_all()); },
              { "net", "db", "net+db", "ui", "ui error", "untagged" } },
            { "reject_all",
              [&] { sink->set_filter(filter::reject_all()); },
              {} },
        };

        for (const Case& c : cases)
        {
            CAPTURE(c.name);
            sink->clear();
            c.set();
            log_tagged();
            sync_backend();
            CHECK(sink->messages() == c.expected);
        }
    }

    TEST_CASE("per sink filter functions")
    {
        auto sink = make_only_sink();

        // Filter functions see the formatted message and all other event data
        sink->set_filter([](const papper::LogEventData& event) {
            return event.message.find("keep") != std::string_view::npos
                   && event.tags.contains(tag_net);
        });

        PAPPER_INFO(tag_net, "keep {}", 1);
        PAPPER_INFO(tag_net, "drop {}", 2);
        PAPPER_INFO("keep {}", 3);
        PAPPER_INFO(tag_net | tag_db, "{} {}", "keep", 4);
        sync_backend();

        CHECK(sink->messages() == Strings{ "keep 1", "keep 4" });
    }

    TEST_CASE("filter function captures state")
    {
        auto sink = make_only_sink();
        auto counter = std::make_shared<int>(0);

        // Lets every other event through. Only called on the backend thread
        sink->set_filter([counter](const papper::LogEventData&) {
            return (*counter)++ % 2 == 0;
        });

        for (int i = 0; i < 6; i++)
        {
            PAPPER_INFO("{}", i);
        }
        sync_backend();

        CHECK(sink->messages() == Strings{ "0", "2", "4" });
        std::shared_ptr<int> result;
        on_backend([&] { result = counter; });
        CHECK(*result == 6);
    }

    TEST_CASE("clear_filter on a sink")
    {
        auto sink = make_only_sink();
        sink->set_filter(filter::reject_all());
        PAPPER_INFO("rejected");
        sink->clear_filter();
        PAPPER_INFO("accepted");
        sync_backend();

        CHECK(sink->messages() == Strings{ "accepted" });
    }

    TEST_CASE("a new filter replaces the previous one")
    {
        auto sink = make_only_sink();
        sink->set_filter(filter::any_of(tag_net));
        sink->set_filter(filter::any_of(tag_db));
        log_tagged();
        sync_backend();

        CHECK(sink->messages() == Strings{ "db", "net+db" });
    }

    TEST_CASE("min level and filter must both pass")
    {
        auto sink = make_only_sink();
        sink->set_min_level(LogLevel::Error);
        sink->set_filter(filter::any_of(tag_ui));
        log_tagged();
        sync_backend();

        CHECK(sink->messages() == Strings{ "ui error" });
    }

    TEST_CASE("filters are independent per sink")
    {
        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        a->set_filter(filter::any_of(tag_net));
        b->set_filter(filter::any_of(tag_ui));

        log_tagged();
        sync_backend();

        CHECK(a->messages() == Strings{ "net", "net+db" });
        CHECK(b->messages() == Strings{ "ui", "ui error" });
    }

    TEST_CASE("per sink patterns")
    {
        auto sink = make_only_sink();

        SUBCASE("simple pattern")
        {
            sink->set_pattern<"[{level}] {message}">();
            PAPPER_WARN("careful {}", "now");
            sync_backend();
            CHECK(sink->formatted() == Strings{ "[WARN] careful now" });
        }

        SUBCASE("every event field")
        {
            papper::set_thread_name("pattern_thread");
            sink->set_pattern<"{level:short}|{thread}|{file}|{line}|{tags}|"
                              "{message}">();
            const int line = __LINE__ + 1;
            PAPPER_ERROR(tag_net | tag_db, "all fields");
            sync_backend();

            CHECK(sink->formatted()
                  == Strings{ "E|pattern_thread|test_config.cpp|"
                              + std::to_string(line)
                              + "| #net #db |all fields" });
        }

        SUBCASE("function name")
        {
            sink->set_pattern<"{function}">();
            PAPPER_INFO("x");
            sync_backend();
            const auto events = sink->events();
            REQUIRE(events.size() == 1);
            CHECK(events[0].formatted == events[0].function_name);
            CHECK_FALSE(events[0].formatted.empty());
        }

        SUBCASE("date and time")
        {
            sink->set_pattern<"{date} {time:HMSns} {time:ns}">();
            PAPPER_INFO("x");
            sync_backend();
            const auto events = sink->events();
            REQUIRE(events.size() == 1);
            // Date and time are shown in local time, but ns is always UTC
            const auto local = events[0].timepoint.in_local_time();
            const auto utc = events[0].timepoint.utc_time;
            CHECK(events[0].formatted
                  == fmt::format(
                      "{:%Y-%m-%d} {:%H:%M:%S}.{:09} {}",
                      std::chrono::floor<std::chrono::days>(local),
                      std::chrono::floor<std::chrono::seconds>(local),
                      (local.time_since_epoch() % std::chrono::seconds(1))
                          .count(),
                      utc.time_since_epoch().count()));
        }

        SUBCASE("long pattern with raised limits")
        {
            sink->set_pattern<"{message}{message}{message}{message}{message}"
                              "{message}{message}{message}{message}{message}"
                              "{message}{message}{message}{message}{message}"
                              "{message}{message}{message}{message}{message}",
                              20>();
            PAPPER_INFO("ab");
            sync_backend();
            std::string expected;
            for (int i = 0; i < 20; i++)
            {
                expected += "ab";
            }
            CHECK(sink->formatted() == Strings{ expected });
        }

        SUBCASE("pattern changes apply to later events only")
        {
            sink->set_pattern<"old {message}">();
            PAPPER_INFO("1");
            sink->set_pattern<"new {message}">();
            PAPPER_INFO("2");
            sync_backend();
            CHECK(sink->formatted() == Strings{ "old 1", "new 2" });
        }
    }

    TEST_CASE("patterns are independent per sink")
    {
        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        a->set_pattern<"a:{message}">();
        b->set_pattern<"b:{level:short}:{message}">();

        PAPPER_DEBUG("m");
        sync_backend();

        CHECK(a->formatted() == Strings{ "a:m" });
        CHECK(b->formatted() == Strings{ "b:D:m" });
    }

    TEST_CASE("per sink colors")
    {
        // A sink that claims to support colors
        auto sink = make_only_sink(true);
        sink->set_pattern<"{color:level}{message}{color:reset}">();

        SUBCASE("colors are enabled by default")
        {
            PAPPER_WARN("w");
            PAPPER_ERROR("e");
            sync_backend();
            CHECK(sink->formatted()
                  == Strings{ "\033[33mw\033[0m", "\033[31me\033[0m" });
        }

        SUBCASE("disable and enable colors")
        {
            sink->disable_colors();
            PAPPER_WARN("plain");
            sink->enable_colors();
            PAPPER_WARN("colored");
            sync_backend();
            CHECK(sink->formatted()
                  == Strings{ "plain", "\033[33mcolored\033[0m" });
        }

        SUBCASE("custom color config")
        {
            papper::ColorConfig colors;
            colors.info = papper::Color{ papper::ColorCode::green,
                                         papper::ColorCode::bold };
            sink->set_colors(colors);
            PAPPER_INFO("custom");
            PAPPER_WARN("default warn");
            sync_backend();
            CHECK(sink->formatted()
                  == Strings{ "\033[32m\033[1mcustom\033[0m",
                              "\033[33mdefault warn\033[0m" });
        }

        SUBCASE("custom color fields in the pattern")
        {
            sink->set_pattern<
                "{c:cyan,underline}{level}{c:reset} {message}">();
            PAPPER_INFO("x");
            sink->disable_colors();
            PAPPER_INFO("y");
            sync_backend();
            CHECK(sink->formatted()
                  == Strings{ "\033[36m\033[4mINFO\033[0m x", "INFO y" });
        }
    }

    TEST_CASE("a sink without color support never writes colors")
    {
        auto sink = make_only_sink(false);
        sink->set_pattern<"{color:level}{message}{color:reset}">();
        sink->enable_colors();
        PAPPER_ERROR("e");
        sync_backend();
        CHECK(sink->formatted() == Strings{ "e" });
    }

} // TEST_SUITE("Config")
