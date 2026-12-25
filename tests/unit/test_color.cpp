#include <doctest/doctest.h>

#include "papper/color.h"
#include "papper/detail/pattern_formatter.h"

using papper::Color;
using papper::ColorCode;
using papper::ColorConfig;

TEST_SUITE("Color")
{

    TEST_CASE("color codes can be looked up by name")
    {
        static_assert(ColorCode::from_name("red") == ColorCode::red);
        static_assert(ColorCode::from_name("reset") == "\033[0m");

        CHECK(ColorCode::from_name("red") == "\033[31m");
        CHECK(ColorCode::from_name("on_bright_white") == "\033[107m");
        CHECK(ColorCode::from_name("bold") == "\033[1m");
        CHECK(ColorCode::from_name("blink") == ColorCode::blink);

        // Every entry in the table can be found by its own name
        for (const auto& [name, code] : ColorCode::name_to_code)
        {
            CAPTURE(name);
            CHECK(ColorCode::from_name(name) == code);
        }
    }

    TEST_CASE("unknown color names map to an empty code")
    {
        CHECK(ColorCode::from_name("not_a_color") == "");
        CHECK(ColorCode::from_name("") == "");
        CHECK(ColorCode::from_name("Red") == "");
    }

    TEST_CASE("Color concatenates its codes")
    {
        const Color single{ ColorCode::green };
        CHECK(single.color == "\033[32m");

        const Color multiple{ ColorCode::red,
                              ColorCode::on_white,
                              ColorCode::bold };
        CHECK(multiple.color == "\033[31m\033[47m\033[1m");

        const Color custom{ "\033[38;5;208m" };
        CHECK(custom.color == "\033[38;5;208m");
    }

    TEST_CASE("default ColorConfig")
    {
        const ColorConfig config;
        CHECK(config.trace.color == "\033[37m\033[2m");
        CHECK(config.debug.color == ColorCode::blue);
        CHECK(config.info.color == ColorCode::white);
        CHECK(config.warn.color == ColorCode::yellow);
        CHECK(config.error.color == ColorCode::red);
        CHECK(config.fatal.color == "\033[91m\033[4m");
    }

    TEST_CASE("get_level_color picks the color of the level")
    {
        ColorConfig config;
        config.trace = Color{ "T" };
        config.debug = Color{ "D" };
        config.info = Color{ "I" };
        config.warn = Color{ "W" };
        config.error = Color{ "E" };
        config.fatal = Color{ "F" };

        using papper::LogLevel;
        using papper::detail::get_level_color;
        CHECK(get_level_color(config, LogLevel::Trace) == "T");
        CHECK(get_level_color(config, LogLevel::Debug) == "D");
        CHECK(get_level_color(config, LogLevel::Info) == "I");
        CHECK(get_level_color(config, LogLevel::Warn) == "W");
        CHECK(get_level_color(config, LogLevel::Error) == "E");
        CHECK(get_level_color(config, LogLevel::Fatal) == "F");
    }

} // TEST_SUITE("Color")
