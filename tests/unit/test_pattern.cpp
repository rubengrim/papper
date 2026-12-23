#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "papper/color.h"
#include "papper/detail/pattern.h"
#include "papper/log_event.h"
#include "papper/tag.h"

using namespace papper;
using papper::detail::ParsingError;
using papper::detail::PatternFormatter;

namespace
{

constexpr Tag net{ "net" };
constexpr Tag db{ "db" };
constexpr TagSet no_tags{};
constexpr TagSet net_db = net | db;

// 2026-11-22 16:08:09.796341126
std::chrono::sys_time<std::chrono::nanoseconds> make_time(int sec = 9,
                                                          long ns = 796341126)
{
    using namespace std::chrono;
    return sys_days{ year{ 2026 } / November / 22 } + hours{ 16 }
           + minutes{ 8 } + seconds{ sec } + nanoseconds{ ns };
}

LogEventData
make_event(LogLevel level = LogLevel::Info, const TagSet& tags = net_db,
           std::chrono::sys_time<std::chrono::nanoseconds> time = make_time(),
           std::chrono::nanoseconds utc_offset = {})
{
    return LogEventData{
        .level = level,
        .tags = tags,
        .thread_name = "worker_1",
        .timepoint = { .utc_time = time, .utc_offset = utc_offset },
        .filename = "/home/user/project/src/main.cpp",
        .function_name = "int main()",
        .linenumber = 42,
        .message = "hello world",
    };
}

template <detail::StaticString Pattern>
std::string format(const LogEventData& event)
{
    std::string out;
    PatternFormatter<Pattern>{}.format(event, out);
    return out;
}

template <detail::StaticString Pattern>
std::string format_colored(const LogEventData& event,
                           const ColorConfig& colors = ColorConfig{})
{
    std::string out;
    PatternFormatter<Pattern>{}.format(event, out, colors);
    return out;
}

template <detail::StaticString Pattern, size_t MaxFields = 16,
          size_t MaxFmtStrLen = 1000>
constexpr ParsingError parse_error()
{
    return detail::parse_pattern<Pattern, MaxFields, MaxFmtStrLen>(false)
        .error;
}

} // namespace

TEST_SUITE("Pattern")
{

    TEST_CASE("parsing valid patterns produces no error")
    {
        static_assert(parse_error<"">() == ParsingError::None);
        static_assert(parse_error<"plain text">() == ParsingError::None);
        static_assert(parse_error<"{message}">() == ParsingError::None);
        static_assert(parse_error<"{level:padded} {level:short}">()
                      == ParsingError::None);
        static_assert(
            parse_error<"{date:Ymd-}{date:mdY-}{date:Ymd/}{date:mdY/}">()
            == ParsingError::None);
        static_assert(parse_error<"{time}{time:ns}{time:HMS}{time:HMSus}"
                                  "{time:HMSns}">()
                      == ParsingError::None);
        static_assert(
            parse_error<"{file}{file:fullpath}{function}{line}{thread}"
                        "{tags}">()
            == ParsingError::None);
        static_assert(parse_error<"{color:level}{c:red,bold}{color:reset}">()
                      == ParsingError::None);
        static_assert(parse_error<"{message:<10}{level:>5}{line:^4}">()
                      == ParsingError::None);
        static_assert(parse_error<"{level:padded:>8}{level:>8:padded}">()
                      == ParsingError::None);
        static_assert(parse_error<"{{escaped}}">() == ParsingError::None);
    }

    TEST_CASE("parsing invalid patterns reports the right error")
    {
        static_assert(parse_error<"{message">()
                      == ParsingError::UnterminatedBrace);
        static_assert(parse_error<"text {">()
                      == ParsingError::UnterminatedBrace);
        static_assert(parse_error<"message}">()
                      == ParsingError::UnmatchedClosingBrace);
        static_assert(parse_error<"{}">() == ParsingError::EmptyField);
        static_assert(parse_error<"{nope}">()
                      == ParsingError::UnknownFieldType);
        static_assert(parse_error<"{level:long}">()
                      == ParsingError::InvalidFieldSpec);
        static_assert(parse_error<"{message:fancy}">()
                      == ParsingError::InvalidFieldSpec);
        static_assert(parse_error<"{date:dmY-}">()
                      == ParsingError::InvalidFieldSpec);
        static_assert(parse_error<"{time:ms}">()
                      == ParsingError::InvalidFieldSpec);
        static_assert(parse_error<"{color:not_a_color}">()
                      == ParsingError::InvalidFieldSpec);
        static_assert(parse_error<"{c:red,nope}">()
                      == ParsingError::InvalidFieldSpec);
        static_assert(parse_error<"{:message}">()
                      == ParsingError::InvalidFieldSyntax);
        static_assert(parse_error<"{message:}">()
                      == ParsingError::InvalidFieldSyntax);
        static_assert(parse_error<"{level:padded:short}">()
                      == ParsingError::InvalidFieldSyntax);
        static_assert(parse_error<"{message}{line}{file}", 2>()
                      == ParsingError::TooManyFields);
        static_assert(parse_error<"{message}{line}", 16, 3>()
                      == ParsingError::ExceedsMaxFmtStrLen);
    }

    TEST_CASE("plain text and escaped braces")
    {
        const auto event = make_event();
        CHECK(format<"">(event) == "");
        CHECK(format<"just text">(event) == "just text");
        CHECK(format<"{{message}}">(event) == "{message}");
        CHECK(format<"{{{message}}}">(event) == "{hello world}");
        CHECK(format<"a}}b{{c">(event) == "a}b{c");
    }

    TEST_CASE("message field")
    {
        CHECK(format<"{message}">(make_event()) == "hello world");
        CHECK(format<"[{message}]">(make_event()) == "[hello world]");
        CHECK(format<"{message}{message}">(make_event())
              == "hello worldhello world");
    }

    TEST_CASE("message containing braces is not interpreted")
    {
        auto event = make_event();
        event.message = "{} {0} {{";
        CHECK(format<"{message}">(event) == "{} {0} {{");
    }

    TEST_CASE("level field")
    {
        struct Case
        {
            LogLevel level;
            const char* plain;
            const char* padded;
            const char* short_name;
        };

        const Case cases[] = {
            { LogLevel::Trace, "TRACE", "TRACE", "T" },
            { LogLevel::Debug, "DEBUG", "DEBUG", "D" },
            { LogLevel::Info, "INFO", "INFO ", "I" },
            { LogLevel::Warn, "WARN", "WARN ", "W" },
            { LogLevel::Error, "ERROR", "ERROR", "E" },
            { LogLevel::Fatal, "FATAL", "FATAL", "F" },
        };

        for (const Case& c : cases)
        {
            CAPTURE(c.plain);
            const auto event = make_event(c.level);
            CHECK(format<"{level}">(event) == c.plain);
            CHECK(format<"{level:padded}">(event) == c.padded);
            CHECK(format<"{level:short}">(event) == c.short_name);
        }
    }

    TEST_CASE("tags field")
    {
        const auto tagged = make_event(LogLevel::Info, net_db);
        const auto untagged = make_event(LogLevel::Info, no_tags);
        CHECK(format<"{tags}">(tagged) == "#net #db");
        CHECK(format<"{tags}">(untagged) == "");
        CHECK(format<"{line}{tags: *} {message}">(tagged)
              == "42 #net #db hello world");
        CHECK(format<"{line}{tags: *} {message}">(untagged)
              == "42 hello world");
    }

    TEST_CASE("surround specs")
    {
        const NamedField fields[] = { { "id", int64_t{ 1 } } };
        auto full = make_event(LogLevel::Info, net_db);
        full.named_fields = fields;
        const auto empty = make_event(LogLevel::Info, no_tags);

        SUBCASE("text is only output around a value")
        {
            CHECK(format<"{line}{tags:*}">(full) == "42#net #db");
            CHECK(format<"{line}{tags:*}">(empty) == "42");
            CHECK(format<"{tags:* }{line}">(full) == "#net #db 42");
            CHECK(format<"{tags:* }{line}">(empty) == "42");
            CHECK(format<"{line}{tags: [*]}">(full) == "42 [#net #db]");
            CHECK(format<"{line}{tags: [*]}">(empty) == "42");
            CHECK(format<"{line}{namedfields: (with *)}">(full)
                  == "42 (with id=1)");
            CHECK(format<"{line}{namedfields: (with *)}">(empty) == "42");
        }

        SUBCASE("braces in the text are output as is")
        {
            CHECK(format<"{namedfields:{*}">(full) == "{id=1");
        }

        SUBCASE("special characters can be escaped")
        {
            CHECK(format<R"({line}{namedfields: fields\: *})">(full)
                  == "42 fields: id=1");
            CHECK(format<R"({line}{namedfields: fields\: *})">(empty) == "42");
            CHECK(format<R"({namedfields:{*\}})">(full) == "{id=1}");
            CHECK(format<R"({namedfields:\{*\}})">(full) == "{id=1}");
            CHECK(format<R"({namedfields:\**\*})">(full) == "*id=1*");
            CHECK(format<R"({namedfields:\\*\\})">(full) == R"(\id=1\)");
            // An escaped backslash doesn't escape what comes after it
            CHECK(format<R"({namedfields:\\\:*})">(full) == R"(\:id=1)");
            // Without a raw string
            CHECK(format<"{namedfields:fields\\: *}">(full)
                  == "fields: id=1");

            CHECK(format<R"(|{namedfields:\:*\}:<8}|)">(full)
                  == "|:id=1}  |");
            // }} after a field is still a literal }
            CHECK(format<R"({namedfields:{*\}}}}{line})">(full)
                  == "{id=1}}42");
            // Backslashes outside of specs are left alone
            CHECK(format<R"(\{line}\:{line})">(full) == R"(\42\:42)");
        }

        SUBCASE("alignment applies to the text and the value")
        {
            CHECK(format<"|{namedfields:[*]:<8}|">(full) == "|[id=1]  |");
            CHECK(format<"|{namedfields:>8:[*]}|">(full) == "|  [id=1]|");
            CHECK(format<"|{namedfields:[*]:<8}|">(empty) == "|        |");
        }

        SUBCASE("several fields in one pattern")
        {
            CHECK(format<"{line}{tags: *}{namedfields: *}">(full)
                  == "42 #net #db id=1");
            CHECK(format<"{line}{tags: *}{namedfields: *}">(empty) == "42");
            CHECK(format<"{tags:<*>}{tags:(*)}{tags}{tags}">(full)
                  == "<#net #db>(#net #db)#net #db#net #db");
        }

        SUBCASE("together with colors")
        {
            const std::string reset{ ColorCode::reset };
            CHECK(format_colored<"{tags: [*]}{color:reset}">(full)
                  == " [#net #db]" + reset);
            CHECK(format_colored<"{tags: [*]}{color:reset}">(empty) == reset);
        }

        SUBCASE("parsing")
        {
            static_assert(parse_error<"{tags:*}{namedfields: [*]}">()
                          == ParsingError::None);
            static_assert(parse_error<"{tags:[*]:<20}{tags:<20:[*]}">()
                          == ParsingError::None);
            static_assert(parse_error<"{tags:[]}">()
                          == ParsingError::InvalidSurroundSpec);
            static_assert(parse_error<"{namedfields:**}">()
                          == ParsingError::InvalidSurroundSpec);
            // Only fields which can be empty support it
            static_assert(parse_error<"{message:[*]}">()
                          == ParsingError::InvalidFieldSpec);
            static_assert(parse_error<R"({tags:\*})">()
                          == ParsingError::InvalidSurroundSpec);
            static_assert(parse_error<R"({tags:\n*})">()
                          == ParsingError::InvalidEscape);
            static_assert(parse_error<R"({tags:*\})">()
                          == ParsingError::UnterminatedBrace);
            static_assert(parse_error<"{tags:}">()
                          == ParsingError::InvalidFieldSyntax);
            static_assert(parse_error<"{tags::*}">()
                          == ParsingError::InvalidFieldSyntax);
            // An unescaped : ends the text
            static_assert(parse_error<"{namedfields: fields: *}">()
                          == ParsingError::InvalidFieldSyntax);
        }
    }

    TEST_CASE("thread, function and line fields")
    {
        const auto event = make_event();
        CHECK(format<"{thread}">(event) == "worker_1");
        CHECK(format<"{function}">(event) == "int main()");
        CHECK(format<"{line}">(event) == "42");
    }

    TEST_CASE("file field")
    {
        auto event = make_event();
        CHECK(format<"{file}">(event) == "main.cpp");
        CHECK(format<"{file:fullpath}">(event)
              == "/home/user/project/src/main.cpp");

        event.filename = "C:\\project\\win.cpp";
        CHECK(format<"{file}">(event) == "win.cpp");

        event.filename = "no_directory.cpp";
        CHECK(format<"{file}">(event) == "no_directory.cpp");
    }

    TEST_CASE("date field")
    {
        const auto event = make_event();
        CHECK(format<"{date}">(event) == "2026-11-22");
        CHECK(format<"{date:Ymd-}">(event) == "2026-11-22");
        CHECK(format<"{date:mdY-}">(event) == "11-22-2026");
        CHECK(format<"{date:Ymd/}">(event) == "2026/11/22");
        CHECK(format<"{date:mdY/}">(event) == "11/22/2026");
    }

    TEST_CASE("time field")
    {
        const auto event = make_event();
        CHECK(format<"{time}">(event) == "16:08:09.796341");
        CHECK(format<"{time:HMS}">(event) == "16:08:09");
        CHECK(format<"{time:HMSus}">(event) == "16:08:09.796341");
        CHECK(format<"{time:HMSns}">(event) == "16:08:09.796341126");
        CHECK(format<"{time:ns}">(event)
              == std::to_string(
                  event.timepoint.utc_time.time_since_epoch().count()));
    }

    TEST_CASE("date and time are local but the ns timestamp is UTC")
    {
        using namespace std::chrono;
        const auto utc_ns = std::to_string(make_time().time_since_epoch().count());

        // Positive offset that crosses into the next day
        const auto ahead
            = make_event(LogLevel::Info, net_db, make_time(), hours{ 9 });
        CHECK(format<"{date} {time:HMSns}">(ahead)
              == "2026-11-23 01:08:09.796341126");
        CHECK(format<"{time:ns}">(ahead) == utc_ns);

        // Negative offset that isn't a whole number of hours
        const auto behind
            = make_event(LogLevel::Info, net_db, make_time(), -minutes{ 210 });
        CHECK(format<"{date} {time:HMSns}">(behind)
              == "2026-11-22 12:38:09.796341126");
        CHECK(format<"{time:ns}">(behind) == utc_ns);
    }

    TEST_CASE("sub-second parts are zero padded")
    {
        const auto event
            = make_event(LogLevel::Info, net_db, make_time(9, 1000));
        CHECK(format<"{time:HMSus}">(event) == "16:08:09.000001");
        CHECK(format<"{time:HMSns}">(event) == "16:08:09.000001000");

        const auto zero = make_event(LogLevel::Info, net_db, make_time(0, 0));
        CHECK(format<"{time:HMSus}">(zero) == "16:08:00.000000");
    }

    TEST_CASE("cached time and date parts are updated when they change")
    {
        PatternFormatter<"{date} {time:HMSns}"> formatter;
        std::string out;

        using namespace std::chrono;
        const auto t1 = make_time(9, 1);
        const auto t2 = make_time(9, 2);  // Same second
        const auto t3 = make_time(10, 3); // Next second
        const auto t4 = t3 + days{ 1 };   // Next day
        const auto t5 = t1;               // Back in time

        const std::pair<sys_time<nanoseconds>, const char*> cases[] = {
            { t1, "2026-11-22 16:08:09.000000001" },
            { t2, "2026-11-22 16:08:09.000000002" },
            { t3, "2026-11-22 16:08:10.000000003" },
            { t4, "2026-11-23 16:08:10.000000003" },
            { t5, "2026-11-22 16:08:09.000000001" },
        };

        for (const auto& [time, expected] : cases)
        {
            out.clear();
            formatter.format(make_event(LogLevel::Info, net_db, time), out);
            CHECK(out == expected);
        }
    }

    TEST_CASE("alignment specs")
    {
        const auto event = make_event(LogLevel::Warn);
        CHECK(format<"[{level:<6}]">(event) == "[WARN  ]");
        CHECK(format<"[{level:>6}]">(event) == "[  WARN]");
        CHECK(format<"[{level:^8}]">(event) == "[  WARN  ]");
        CHECK(format<"[{level:padded:>7}]">(event) == "[  WARN ]");
        CHECK(format<"[{level:>7:padded}]">(event) == "[  WARN ]");
        CHECK(format<"[{line:>5}]">(event) == "[   42]");
        CHECK(format<"[{thread:<10}]">(event) == "[worker_1  ]");
        // Values longer than the width are not truncated
        CHECK(format<"[{message:<3}]">(event) == "[hello world]");
    }

    TEST_CASE("a combined pattern")
    {
        const auto event = make_event(LogLevel::Error);
        CHECK(format<"[{date} {time:HMS}] {level:padded} {file}:{line} "
                     "({thread}){tags: *} {message}">(event)
              == "[2026-11-22 16:08:09] ERROR main.cpp:42 (worker_1) #net #db "
                 "hello world");
    }

    TEST_CASE("color fields")
    {
        ColorConfig colors;
        colors.warn = Color{ ColorCode::yellow };
        colors.error = Color{ ColorCode::red, ColorCode::bold };

        const auto warn = make_event(LogLevel::Warn);
        const auto error = make_event(LogLevel::Error);

        SUBCASE("level color when formatting with colors")
        {
            CHECK(format_colored<"{color:level}{message}{color:reset}">(warn,
                                                                        colors)
                  == "\033[33mhello world\033[0m");
            CHECK(format_colored<"{color:level}{message}{color:reset}">(error,
                                                                        colors)
                  == "\033[31m\033[1mhello world\033[0m");
        }

        SUBCASE("color fields are dropped when formatting without colors")
        {
            CHECK(format<"{color:level}{message}{color:reset}">(warn)
                  == "hello world");
            CHECK(format<"{c:red,bold}{level} {message}{c:reset}">(warn)
                  == "WARN hello world");
        }

        SUBCASE("custom colors")
        {
            CHECK(format_colored<"{c:red}x{c:reset}">(warn)
                  == "\033[31mx\033[0m");
            CHECK(format_colored<"{color:green,on_black,underline}x">(warn)
                  == "\033[32m\033[40m\033[4mx");
        }

        SUBCASE("level color mixed with other fields")
        {
            CHECK(format_colored<"{level} {color:level}{message}{color:reset} "
                                 "{line}">(error, colors)
                  == "ERROR \033[31m\033[1mhello world\033[0m 42");
            CHECK(format<"{level} {color:level}{message}{color:reset} {line}">(
                      error)
                  == "ERROR hello world 42");
        }

        SUBCASE("default color config")
        {
            CHECK(format_colored<"{color:level}">(make_event(LogLevel::Info))
                  == ColorCode::white);
            CHECK(format_colored<"{color:level}">(make_event(LogLevel::Fatal))
                  == "\033[91m\033[4m");
        }
    }

    TEST_CASE("named fields")
    {
        auto event = make_event();
        const auto with_fields = [&event](std::span<const NamedField> fields) {
            event.named_fields = fields;
            return event;
        };

        SUBCASE("every value type")
        {
            const NamedField fields[] = {
                { "b", true },         { "c", 'x' },
                { "d", 1.5 },          { "i", int64_t{ -3 } },
                { "u", uint64_t{ 7 } }, { "s", std::string_view{ "bob" } },
            };
            CHECK(format<"{namedfields}">(with_fields(fields))
                  == "b=true, c=x, d=1.5, i=-3, u=7, s=bob");
        }

        SUBCASE("ambiguous text is quoted and escaped")
        {
            const auto format_text = [&](std::string_view text) {
                const NamedField fields[] = { { "s", text } };
                return format<"{namedfields}">(with_fields(fields));
            };
            CHECK(format_text("bob, admin=true") == R"(s="bob, admin=true")");
            CHECK(format_text("a b") == R"(s="a b")");
            CHECK(format_text("a,b") == R"(s="a,b")");
            CHECK(format_text("a=b") == R"(s="a=b")");
            CHECK(format_text(R"(say "hi" \o)") == R"(s="say \"hi\" \\o")");
            CHECK(format_text("a\nb\r\tc") == R"(s="a\nb\r\tc")");
            // A backslash alone isn't ambiguous
            CHECK(format_text(R"(C:\dir)") == R"(s=C:\dir)");
            CHECK(format_text("") == "s=");

            const NamedField fields[] = { { "c", ' ' } };
            CHECK(format<"{namedfields}">(with_fields(fields)) == R"(c=" ")");
        }

        SUBCASE("no fields")
        {
            CHECK(format<"{message}{namedfields}">(event) == "hello world");
        }
    }

    TEST_CASE("format appends to the output")
    {
        std::string out = "prefix: ";
        PatternFormatter<"{message}">{}.format(make_event(), out);
        CHECK(out == "prefix: hello world");
    }

    TEST_CASE("clone produces an equivalent formatter")
    {
        std::unique_ptr<detail::PatternFormatterBase> original
            = std::make_unique<PatternFormatter<"{level:short}|{message}">>();
        std::unique_ptr<detail::PatternFormatterBase> clone
            = original->clone();
        REQUIRE(clone != nullptr);
        CHECK(clone.get() != original.get());

        std::string a, b;
        original->format(make_event(LogLevel::Debug), a);
        clone->format(make_event(LogLevel::Debug), b);
        CHECK(a == "D|hello world");
        CHECK(a == b);
    }

    TEST_CASE("long patterns with custom limits")
    {
        const auto event = make_event();
        // 20 fields would not fit in the default of 16
        std::string out;
        PatternFormatter<
            "{line}{line}{line}{line}{line}{line}{line}{line}{line}"
            "{line}{line}{line}{line}{line}{line}{line}{line}{line}"
            "{line}{line}",
            20>{}
            .format(event, out);
        CHECK(out == "4242424242424242424242424242424242424242");
    }

} // TEST_SUITE("Pattern")
