// Integration tests for the logging macros and argument handling

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

#include <fmt/format.h>

#include "helpers/test_helpers.h"
#include "papper/papper.h"

using namespace papper_test;
using papper::LogLevel;

namespace
{

constexpr papper::Tag tag_net{ "net" };
constexpr papper::Tag tag_db{ "db" };
constexpr papper::Tag tag_ui{ "ui" };

enum class Fruit
{
    Apple,
    Banana,
};

std::string_view format_as(Fruit f)
{
    return f == Fruit::Apple ? "apple" : "banana";
}

struct Point
{
    int x;
    int y;
};

uint32_t log_from_named_function()
{
    const uint32_t line = __LINE__ + 1;
    PAPPER_INFO("from a named function");
    return line;
}

} // namespace

// A trivially copyable user type that is encoded with a memcpy and formatted
// with a custom fmt formatter
template <>
inline constexpr bool papper::enable_simple_codec<Point> = true;

template <>
struct fmt::formatter<Point> : fmt::formatter<std::string_view>
{
    // Must be generic over the context, since papper formats with compiled
    // format strings into a std::string back inserter
    template <typename FormatContext>
    auto format(const Point& p, FormatContext& ctx) const
    {
        return fmt::format_to(ctx.out(), "({}, {})", p.x, p.y);
    }
};

TEST_SUITE("Logging")
{

    TEST_CASE("every level macro logs with its level")
    {
        auto sink = make_only_sink();

        PAPPER_TRACE("trace");
        PAPPER_DEBUG("debug");
        PAPPER_INFO("info");
        PAPPER_WARN("warn");
        PAPPER_ERROR("error");
        PAPPER_FATAL("fatal");
        REQUIRE(sync_backend() == papper::BackendCallbackResult::Succeeded);

        const auto events = sink->events();
        REQUIRE(events.size() == 6);
        const LogLevel levels[]
            = { LogLevel::Trace, LogLevel::Debug, LogLevel::Info,
                LogLevel::Warn,  LogLevel::Error, LogLevel::Fatal };
        const char* messages[]
            = { "trace", "debug", "info", "warn", "error", "fatal" };
        for (size_t i = 0; i < 6; i++)
        {
            CHECK(events[i].level == levels[i]);
            CHECK(events[i].message == messages[i]);
        }
    }

    TEST_CASE("every blocking level macro logs with its level")
    {
        auto sink = make_only_sink();

        PAPPER_TRACE_B("trace {}", 0);
        PAPPER_DEBUG_B("debug {}", 1);
        PAPPER_INFO_B("info {}", 2);
        PAPPER_WARN_B("warn {}", 3);
        PAPPER_ERROR_B("error {}", 4);
        PAPPER_FATAL_B("fatal {}", 5);
        sync_backend();

        const auto events = sink->events();
        REQUIRE(events.size() == 6);
        CHECK(events[0].level == LogLevel::Trace);
        CHECK(events[0].message == "trace 0");
        CHECK(events[3].level == LogLevel::Warn);
        CHECK(events[3].message == "warn 3");
        CHECK(events[5].level == LogLevel::Fatal);
        CHECK(events[5].message == "fatal 5");
    }

    TEST_CASE("arithmetic arguments")
    {
        auto sink = make_only_sink();

        const int i = -42;
        const unsigned u = 42u;
        const int64_t big = INT64_MAX;
        const uint8_t small = 200;
        const double d = 2.5;
        const float f = 0.25f;
        const bool b = true;
        const char c = 'x';
        PAPPER_INFO("{} {} {} {} {} {} {} {}", i, u, big, small, d, f, b, c);
        PAPPER_INFO("{} {}", 1, 2.0);
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 2);
        CHECK(messages[0] == "-42 42 9223372036854775807 200 2.5 0.25 true x");
        CHECK(messages[1] == "1 2");
    }

    TEST_CASE("string arguments")
    {
        auto sink = make_only_sink();

        const char* cstr = "c-string";
        char mutable_buf[] = "mutable";
        char* mutable_cstr = mutable_buf;
        const char array[16] = "array";
        const std::string str = "std::string";
        const std::string_view sv = "string_view";
        const char* null_cstr = nullptr;
        const std::string empty;

        PAPPER_INFO("{}", cstr);
        PAPPER_INFO("{}", mutable_cstr);
        PAPPER_INFO("{}", array);
        PAPPER_INFO("{}", str);
        PAPPER_INFO("{}", sv);
        PAPPER_INFO("{}", "literal");
        PAPPER_INFO("[{}]", null_cstr);
        PAPPER_INFO("[{}]", empty);
        PAPPER_INFO("{}", std::string{ "temporary" });
        PAPPER_INFO("{} {} {}", cstr, str, sv);
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 10);
        CHECK(messages[0] == "c-string");
        CHECK(messages[1] == "mutable");
        CHECK(messages[2] == "array");
        CHECK(messages[3] == "std::string");
        CHECK(messages[4] == "string_view");
        CHECK(messages[5] == "literal");
        CHECK(messages[6] == "[]");
        CHECK(messages[7] == "[]");
        CHECK(messages[8] == "temporary");
        CHECK(messages[9] == "c-string std::string string_view");
    }

    TEST_CASE("arguments are copied at the log call")
    {
        auto sink = make_only_sink();

        std::string str = "original";
        char buf[16] = "original";
        PAPPER_INFO("{} {}", str, buf);
        str = "changed";
        buf[0] = 'X';
        sync_backend();

        REQUIRE(sink->size() == 1);
        CHECK(sink->messages()[0] == "original original");
    }

    TEST_CASE("pointers, chrono types and user types")
    {
        auto sink = make_only_sink();

        int x = 0;
        void* ptr = &x;
        PAPPER_INFO("{}", ptr);
        PAPPER_INFO("{}", static_cast<void*>(nullptr));
        PAPPER_INFO(
            "{} {}", std::chrono::milliseconds(250), std::chrono::seconds(3));
        PAPPER_INFO("{} {}", Fruit::Apple, Fruit::Banana);
        const Point point{ 3, -4 };
        PAPPER_INFO("{}", point);
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 5);
        CHECK(messages[0] == fmt::format("{}", ptr));
        CHECK(messages[1] == "0x0");
        CHECK(messages[2] == "250ms 3s");
        CHECK(messages[3] == "apple banana");
        CHECK(messages[4] == "(3, -4)");
    }

    TEST_CASE("format specs and escaped braces")
    {
        auto sink = make_only_sink();

        PAPPER_INFO("[{:>6}] [{:<6}] [{:^7}]", 42, "ab", "mid");
        PAPPER_INFO("{:.3f} {:e} {:08.2f}", 3.14159, 1234.5, -1.5);
        PAPPER_INFO("{:x} {:#X} {:b} {:o}", 255, 255, 5, 8);
        PAPPER_INFO("{1} {0} {1}", "a", "b");
        PAPPER_INFO("{{}} {{{}}}", 7);
        PAPPER_INFO("{:*^9}", "hi");
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 6);
        CHECK(messages[0] == "[    42] [ab    ] [  mid  ]");
        CHECK(messages[1] == "3.142 1.234500e+03 -0001.50");
        CHECK(messages[2] == "ff 0XFF 101 10");
        CHECK(messages[3] == "b a b");
        CHECK(messages[4] == "{} {7}");
        CHECK(messages[5] == "***hi****");
    }

    TEST_CASE("messages without format arguments")
    {
        auto sink = make_only_sink();

        PAPPER_INFO("no args");
        PAPPER_INFO("");
        PAPPER_INFO_B("blocking no args");
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 3);
        CHECK(messages[0] == "no args");
        CHECK(messages[1] == "");
        CHECK(messages[2] == "blocking no args");
    }

    TEST_CASE("many arguments")
    {
        auto sink = make_only_sink();

        PAPPER_INFO("{}{}{}{}{}{}{}{}{}{}{}{}{}{}{}{}{}{}{}{}",
                    0,
                    1,
                    2,
                    3,
                    4,
                    5,
                    6,
                    7,
                    8,
                    9,
                    "a",
                    "b",
                    "c",
                    "d",
                    "e",
                    'f',
                    'g',
                    'h',
                    'i',
                    'j');
        sync_backend();

        REQUIRE(sink->size() == 1);
        CHECK(sink->messages()[0] == "0123456789abcdefghij");
    }

    TEST_CASE("large string arguments")
    {
        auto sink = make_only_sink();

        const std::string big(200000, 'q');
        PAPPER_INFO("{}", big);
        PAPPER_INFO_B("{}|{}", big, big);
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 2);
        CHECK(messages[0] == big);
        CHECK(messages[1] == big + "|" + big);
    }

    TEST_CASE("events from one thread arrive in order")
    {
        auto sink = make_only_sink();

        constexpr int n = 5000;
        for (int i = 0; i < n; i++)
        {
            PAPPER_INFO_B("{}", i);
        }
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == n);
        for (int i = 0; i < n; i++)
        {
            REQUIRE(messages[i] == std::to_string(i));
        }
    }

    TEST_CASE("the same call site logs different arguments")
    {
        auto sink = make_only_sink();

        for (int i = 0; i < 3; i++)
        {
            PAPPER_WARN("iteration {} of {}", i, std::string(i, '*'));
        }
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 3);
        CHECK(messages[0] == "iteration 0 of ");
        CHECK(messages[1] == "iteration 1 of *");
        CHECK(messages[2] == "iteration 2 of **");
    }

    TEST_CASE("tags")
    {
        auto sink = make_only_sink();
        sink->set_formatter<"{tags:* }{message}">();

        PAPPER_INFO(tag_net, "single tag");
        PAPPER_INFO(tag_net | tag_db, "two tags {}", 2);
        PAPPER_ERROR_B(tag_net | tag_db | tag_ui, "three tags {} {}", "x", 3);
        PAPPER_INFO("no tags");
        sync_backend();

        const auto events = sink->events();
        REQUIRE(events.size() == 4);

        CHECK(events[0].message == "single tag");
        CHECK(events[0].tags->contains(tag_net));
        CHECK_FALSE(events[0].tags->contains(tag_db));
        CHECK(events[0].formatted == "#net single tag");

        CHECK(events[1].message == "two tags 2");
        CHECK(events[1].tags->contains(tag_net));
        CHECK(events[1].tags->contains(tag_db));
        CHECK(events[1].formatted == "#net #db two tags 2");

        CHECK(events[2].level == LogLevel::Error);
        CHECK(events[2].message == "three tags x 3");
        CHECK(events[2].tags->contains(tag_ui));
        CHECK(events[2].formatted == "#net #db #ui three tags x 3");

        CHECK(events[3].message == "no tags");
        CHECK_FALSE(events[3].tags->contains(tag_net));
        CHECK(events[3].formatted == "no tags");
    }

    TEST_CASE("source location")
    {
        auto sink = make_only_sink();

        const uint32_t line = __LINE__ + 1;
        PAPPER_INFO("here");
        const uint32_t fn_line = log_from_named_function();
        sync_backend();

        const auto events = sink->events();
        REQUIRE(events.size() == 2);

        CHECK(events[0].line == line);
        CHECK(std::string_view{ events[0].filename }.ends_with(
            "test_logging.cpp"));

        CHECK(events[1].line == fn_line);
        CHECK(events[1].function_name.find("log_from_named_function")
              != std::string::npos);
    }

    TEST_CASE("timestamps are the UTC wall clock time of the log call")
    {
        auto sink = make_only_sink();

        const auto before = utc_now();
        PAPPER_INFO("first");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        PAPPER_INFO("second");
        const auto after = utc_now();
        sync_backend();

        const auto events = sink->events();
        REQUIRE(events.size() == 2);

        // Allow for some error in the tsc to wall clock conversion
        const auto tolerance = std::chrono::milliseconds(50);
        CHECK(events[0].timepoint.utc_time >= before - tolerance);
        CHECK(events[1].timepoint.utc_time <= after + tolerance);
        CHECK(events[1].timepoint.utc_time - events[0].timepoint.utc_time
              >= std::chrono::milliseconds(19));
    }

    TEST_CASE("timestamp is taken at the call, not when the backend processes")
    {
        auto sink = make_only_sink();

        {
            BackendStaller staller;
            PAPPER_INFO("logged while backend is stalled");
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        const auto processed = utc_now();
        sync_backend();

        const auto events = sink->events();
        REQUIRE(events.size() == 1);
        CHECK(processed - events[0].timepoint.utc_time
              >= std::chrono::milliseconds(90));
    }

    TEST_CASE("default thread name")
    {
        auto sink = make_only_sink();

        PAPPER_INFO("x");
        sync_backend();

        const auto events = sink->events();
        REQUIRE(events.size() == 1);
        CHECK(
            std::string_view{ events[0].thread_name }.starts_with("thread_"));
    }

    TEST_CASE("log macros can be used as single statements")
    {
        auto sink = make_only_sink();

        // The macros expand to a single statement, so they work in an if/else
        // without braces
        const bool condition = true;
        if (condition)
            PAPPER_INFO("then");
        else
            PAPPER_INFO("else");

        if (!condition)
            PAPPER_WARN_B("not taken {}", 1);
        else
            PAPPER_WARN_B("taken {}", 2);

        for (int i = 0; i < 2; i++)
            PAPPER_DEBUG("loop {}", i);
        sync_backend();

        const auto messages = sink->messages();
        REQUIRE(messages.size() == 4);
        CHECK(messages[0] == "then");
        CHECK(messages[1] == "taken 2");
        CHECK(messages[2] == "loop 0");
        CHECK(messages[3] == "loop 1");
    }

} // TEST_SUITE("Logging")
