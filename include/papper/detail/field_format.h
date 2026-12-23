#pragma once

#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include <fmt/compile.h>
#include <fmt/format.h>

#include "papper/detail/field.h"

namespace papper::detail
{

// Appends text as is, unless it contains characters that would make it unclear
// where the field value ends. In that case it's quoted and escaped
inline void append_field_text(std::string& out, const std::string_view text)
{
    if (text.find_first_of(" ,=\"\n\r\t") == std::string_view::npos)
    {
        out += text;
        return;
    }

    out += '"';
    for (const char c : text)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += c;
        }
    }
    out += '"';
}

// Takes a span of NamedFields and appends them to the string, handling
// quoting and escaping
inline void append_named_fields(std::string& out,
                                const std::span<const NamedField> fields)
{
    out += ' ';
    if (fields.empty())
    {
        return;
    }

    bool is_first = true;
    for (const NamedField& field : fields)
    {
        if (!is_first)
        {
            out += ", ";
        }
        is_first = false;

        out += field.name;
        out += '=';

        std::visit(
            [&out](const auto& value) {
                using T = std::remove_cvref_t<decltype(value)>;
                if constexpr (std::is_same_v<T, std::string_view>)
                {
                    append_field_text(out, value);
                }
                else if constexpr (std::is_same_v<T, char>)
                {
                    append_field_text(out, std::string_view{ &value, 1 });
                }
                else
                {
                    fmt::format_to(
                        std::back_inserter(out), FMT_COMPILE("{}"), value);
                }
            },
            field.value);
    }

    out += ' ';
}

}
