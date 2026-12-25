#pragma once

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include <fmt/compile.h>
#include <fmt/format.h>

/* Helpers to format and escape text so it is safe for sink output */

namespace papper::detail
{

// Returns the length of the UTF-8 character that text starts with, or 0 if
// it doesn't start with a valid one
inline size_t get_utf8_char_length(const std::string_view text)
{
    const auto byte_in_range
        = [text](const size_t i, const uint8_t min, const uint8_t max) {
              return i < text.size() && (uint8_t)text[i] >= min
                     && (uint8_t)text[i] <= max;
          };

    const uint8_t first = (uint8_t)text[0];

    if (first < 0x80)
    {
        return 1;
    }
    else if (first >= 0xC2 && first <= 0xDF)
    {
        return byte_in_range(1, 0x80, 0xBF) ? 2 : 0;
    }
    else if (first >= 0xE0 && first <= 0xEF)
    {
        // The narrower ranges exclude overlong encodings and surrogates
        const uint8_t min = first == 0xE0 ? 0xA0 : 0x80;
        const uint8_t max = first == 0xED ? 0x9F : 0xBF;
        return byte_in_range(1, min, max) && byte_in_range(2, 0x80, 0xBF) ? 3
                                                                          : 0;
    }
    else if (first >= 0xF0 && first <= 0xF4)
    {
        // The narrower ranges exclude overlong encodings and characters
        // above U+10FFFF
        const uint8_t min = first == 0xF0 ? 0x90 : 0x80;
        const uint8_t max = first == 0xF4 ? 0x8F : 0xBF;
        return byte_in_range(1, min, max) && byte_in_range(2, 0x80, 0xBF)
                       && byte_in_range(3, 0x80, 0xBF)
                   ? 4
                   : 0;
    }

    return 0;
}

}

namespace papper
{

// Escapes '"', '\\' and control characters in the text, cleans up invalid
// characters, and appends the result to the string
inline void append_escaped(std::string& out, const std::string_view text)
{
    // TODO: Instead of adding each char one by one, find the next
    // occurance of a char that needs to be escaped and copy everything up
    // to that point in one out.append()

    size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (c == '"' || c == '\\')
        {
            out += '\\';
            out += c;
            i++;
        }
        else if ((uint8_t)c < 0x20)
        {
            // Control characters need to be escaped
            switch (c)
            {
            case '\n': {

                out += "\\n";
                break;
            }
            case '\r': {

                out += "\\r";
                break;
            }
            case '\t': {

                out += "\\t";
                break;
            }
            default: {

                fmt::format_to(std::back_inserter(out),
                               FMT_COMPILE("\\u{:04x}"),
                               (uint32_t)c);
            }
            }

            i++;
        }
        else if ((uint8_t)c < 0x80)
        {
            // Regular ascii character
            out += c;
            i++;
        }
        else
        {
            // Remaining characters may be longer than a byte, and might
            // also be invalid
            const size_t length = detail::get_utf8_char_length(text.substr(i));
            if (length == 0) // Invalid
            {
                out += "\xEF\xBF\xBD"; // U+FFFD
                i++;
            }
            else
            {
                out.append(text, i, length);
                i += length;
            }
        }
    }
}

inline void append_escaped_and_quoted(std::string& out,
                                      const std::string_view text)
{
    out += '"';
    append_escaped(out, text);
    out += '"';
}

// Appends the float/double to the string
//
// Whole numbers like 2.0 will always be formatted to "2.0" and not "2"
//
// non_finite_marker can optionally be set to replace non finite values
// with a specific string. This is useful for JSON which needs "null" for non
// finite values. If it is not set, "nan", "inf" or "-inf" will be used for
// respective non finite values
template <std::floating_point T>
inline void
append_floating_point(std::string& out, const T value,
                      const std::optional<std::string_view> non_finite_marker
                      = {})
{
    const bool is_finite = std::isfinite(value);
    if (non_finite_marker.has_value() && !is_finite)
    {
        out += non_finite_marker.value();
        return;
    }

    const size_t start = out.size();
    fmt::format_to(std::back_inserter(out), FMT_COMPILE("{}"), value);

    // fmt formats 2.0 as "2", so add .0 in cases where . is missing
    // from the string and the double wasn't formatted in e notation
    if (is_finite && out.find_first_of(".e", start) == std::string::npos)
    {
        out += ".0";
    }
}

}
