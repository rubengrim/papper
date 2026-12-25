#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>

#include "papper/json_formatter.h"
#include "papper/log_event.h"
#include "papper/tag.h"

using namespace papper;

namespace
{

constexpr Tag net{ "net" };
constexpr Tag quoted{ "a \"b\"" };
constexpr detail::SizedTagSet<0> no_tags_set{ TagSet{} };
constexpr detail::SizedTagSet<2> two_tags_set{ net | quoted };
constexpr TagSetView no_tags = no_tags_set.get_view();
constexpr TagSetView two_tags = two_tags_set.get_view();

// Every key left out, so that tests can enable just what they need
JsonConfig no_keys()
{
    return { .timestamp = "",
             .level = "",
             .file = "",
             .line = "",
             .function = "",
             .thread = "",
             .tags = "",
             .message = "",
             .named_fields = "" };
}

LogEventData make_event(const TagSetView& tags = no_tags)
{
    using namespace std::chrono;
    return LogEventData{
        .level = LogLevel::Warn,
        .tags = tags,
        .thread_name = "",
        .timepoint = { .utc_time = sys_days{ year{ 2026 } / November / 22 }
                                   + hours{ 23 } + minutes{ 8 } + seconds{ 9 }
                                   + nanoseconds{ 796341126 },
                       .utc_offset = hours{ 1 } },
        .filename = "/home/user/project/main.cpp",
        .function_name = "int main()",
        .linenumber = 42,
        .message = "hello",
    };
}

std::string format(const LogEventData& event, const JsonConfig& config = {})
{
    std::string out;
    JsonFormatter{ config }.format(event, out);
    return out;
}

std::string format_message(std::string_view message)
{
    JsonConfig config = no_keys();
    config.message = "m";
    LogEventData event = make_event();
    event.message = message;
    return format(event, config);
}

std::string format_field(const NamedField& field)
{
    JsonConfig config = no_keys();
    config.named_fields = "f";
    LogEventData event = make_event();
    event.named_fields = { &field, 1 };
    return format(event, config);
}

}

TEST_SUITE("JsonFormatter")
{

    TEST_CASE("default configuration")
    {
        SUBCASE("every value present")
        {
            const NamedField fields[]
                = { { "id", int64_t{ 1 } },
                    { "user", std::string_view{ "bob" } } };
            LogEventData event = make_event(two_tags);
            event.thread_name = "worker_1";
            event.named_fields = fields;
            // The time is in UTC even though the event has an UTC offset
            CHECK(format(event)
                  == R"({"timestamp":"2026-11-22T23:08:09.796341Z",)"
                     R"("level":"WARN","file":"main.cpp","line":42,)"
                     R"-("function":"int main()",)-"
                     R"("thread":"worker_1","tags":["net","a \"b\""],)"
                     R"("message":"hello","fields":{"id":1,"user":"bob"}})"
                     "\n");
        }

        SUBCASE("empty values are left out")
        {
            CHECK(format(make_event())
                  == R"({"timestamp":"2026-11-22T23:08:09.796341Z",)"
                     R"("level":"WARN","file":"main.cpp","line":42,)"
                     R"-("function":"int main()","message":"hello"})-"
                     "\n");
        }
    }

    TEST_CASE("configuration")
    {
        SUBCASE("keys can be renamed and left out")
        {
            JsonConfig config = no_keys();
            config.level = "severity";
            config.function = "a \"key\"";
            CHECK(format(make_event(two_tags), config)
                  == "{\"severity\":\"WARN\",\"a \\\"key\\\"\":\"int "
                     "main()\"}\n");
        }

        SUBCASE("everything left out")
        {
            CHECK(format(make_event(), no_keys()) == "{}\n");
        }
    }

    TEST_CASE("flattened fields")
    {
        const NamedField fields[] = { { "id", int64_t{ 1 } },
                                      { "level", int64_t{ 3 } },
                                      { "thread", 'x' } };
        LogEventData event = make_event();
        event.named_fields = fields;

        JsonConfig config = no_keys();
        config.level = "level";
        config.named_fields = "fields";
        config.flatten_named_fields = true;

        SUBCASE("fields that match another key are prefixed")
        {
            CHECK(format(event, config)
                  == R"({"level":"WARN","id":1,"fields.level":3,)"
                     R"("thread":"x"})"
                     "\n");
        }

        SUBCASE("keys missing from the event are still reserved")
        {
            config.thread = "thread";
            CHECK(format(event, config)
                  == R"({"level":"WARN","id":1,"fields.level":3,)"
                     R"("fields.thread":"x"})"
                     "\n");
        }

        SUBCASE("renamed and escaped keys")
        {
            const NamedField field{ "a \"b\"", true };
            event.named_fields = { &field, 1 };
            config.level = "a \"b\"";
            config.named_fields = "\"f\"";
            CHECK(format(event, config)
                  == R"({"a \"b\"":"WARN","\"f\".a \"b\"":true})"
                     "\n");
        }

        SUBCASE("only fields")
        {
            config.level = "";
            CHECK(format(event, config)
                  == R"({"id":1,"level":3,"thread":"x"})"
                     "\n");
        }

        SUBCASE("no fields in the event")
        {
            event.named_fields = {};
            CHECK(format(event, config) == "{\"level\":\"WARN\"}\n");
        }

        SUBCASE("an empty fields key leaves the fields out")
        {
            config.named_fields = "";
            CHECK(format(event, config) == "{\"level\":\"WARN\"}\n");
        }
    }

    TEST_CASE("field value types")
    {
        using Limits = std::numeric_limits<double>;
        CHECK(format_field({ "x", true }) == "{\"f\":{\"x\":true}}\n");
        CHECK(format_field({ "x", 1.5 }) == "{\"f\":{\"x\":1.5}}\n");
        // Doubles always look like floating point numbers
        CHECK(format_field({ "x", 2.0 }) == "{\"f\":{\"x\":2.0}}\n");
        CHECK(format_field({ "x", -0.0 }) == "{\"f\":{\"x\":-0.0}}\n");
        CHECK(format_field({ "x", 1e100 }) == "{\"f\":{\"x\":1e+100}}\n");
        CHECK(format_field({ "x", int64_t{ INT64_MIN } })
              == "{\"f\":{\"x\":-9223372036854775808}}\n");
        CHECK(format_field({ "x", uint64_t{ UINT64_MAX } })
              == "{\"f\":{\"x\":18446744073709551615}}\n");
        CHECK(format_field({ "x", 'c' }) == "{\"f\":{\"x\":\"c\"}}\n");
        CHECK(format_field({ "x", '"' }) == "{\"f\":{\"x\":\"\\\"\"}}\n");
        CHECK(format_field({ "\"", std::string_view{ "" } })
              == "{\"f\":{\"\\\"\":\"\"}}\n");
        // Not supported by JSON
        CHECK(format_field({ "x", Limits::quiet_NaN() })
              == "{\"f\":{\"x\":null}}\n");
        CHECK(format_field({ "x", -Limits::infinity() })
              == "{\"f\":{\"x\":null}}\n");
    }

    TEST_CASE("text is escaped")
    {
        CHECK(format_message("a\"b\\c/") == "{\"m\":\"a\\\"b\\\\c/\"}\n");
        CHECK(format_message("\n\r\t") == "{\"m\":\"\\n\\r\\t\"}\n");
        CHECK(format_message({ "\0\x1b\x1f\x7f", 4 })
              == "{\"m\":\"\\u0000\\u001b\\u001f\x7f\"}\n");
    }

    TEST_CASE("text is always valid UTF-8")
    {
        const std::string valid = "\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80";
        CHECK(format_message(valid) == "{\"m\":\"" + valid + "\"}\n");

        const std::string bad = "\xEF\xBF\xBD";
        const auto expect = [](const std::string& text) {
            return "{\"m\":\"" + text + "\"}\n";
        };
        CHECK(format_message("a\xFF"
                             "b")
              == expect("a" + bad + "b"));
        // Cut off in the middle of a character
        CHECK(format_message("\xE2\x82") == expect(bad + bad));
        CHECK(format_message("\xC3\"") == expect(bad + "\\\""));
        // Overlong encoding, surrogate and above U+10FFFF
        CHECK(format_message("\xC0\x80") == expect(bad + bad));
        CHECK(format_message("\xE0\x80\x80") == expect(bad + bad + bad));
        CHECK(format_message("\xED\xA0\x80") == expect(bad + bad + bad));
        CHECK(format_message("\xF4\x90\x80\x80")
              == expect(bad + bad + bad + bad));
    }

    TEST_CASE("colors are ignored")
    {
        std::string colored;
        JsonFormatter{}.format_colored(make_event(), colored, ColorConfig{});
        CHECK(colored == format(make_event()));
    }

    TEST_CASE("format appends to the output")
    {
        std::string out = "prefix";
        JsonFormatter{ no_keys() }.format(make_event(), out);
        CHECK(out == "prefix{}\n");
    }
}
