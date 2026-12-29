#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <exception>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <fmt/args.h>
#include <fmt/chrono.h>
#include <fmt/compile.h>
#include <fmt/format.h>

#include "papper/color.h"
#include "papper/detail/globals.h"
#include "papper/detail/static_string.h"
#include "papper/detail/time_format.h"
#include "papper/diagnostics.h"
#include "papper/field.h"
#include "papper/formatter.h"
#include "papper/level.h"
#include "papper/log_event.h"
#include "papper/tag.h"

namespace papper::detail
{

enum class PatternFieldType
{
    Level,
    Tags,
    NamedFields,
    ThreadName,
    Date,
    Time,
    File,
    Function,
    Line,
    Message,
    Color,
};

enum class PatternFieldSpec
{
    None,
    LevelPadded,  // Level names are padded so they take up the same space:
                  // "INFO" becomes "INFO "
    LevelShort,   // "I" and "D" instead of "INFO" and "DEBUG"
    DateYMD,      // 2026-11-22
    DateMDY,      // 11-22-2026
    DateYMDSlash, // 2026/11/22
    DateMDYSlash, // 11/22/2026
    TimeNS,       // Raw nanosecond UTC timestamp
    TimeHMS,      // 16:08:09
    TimeHMSus,    // 16:08:09.796341
    TimeHMSns,    // 16:08:09.796341126
    FileNameOnly, // file.txt
    ColorLevel,   // Will use the log level color
    ColorReset,   // Ansi reset code
    ColorCustom,  // Any combination of color specs, for example
                  // "red,underline,bold"
    Surround, // Will surround the field with whatever is around the * in the
              // spec, and evaluate to nothing if the field value is empty
};

struct PatternField
{
    PatternFieldType type;
    PatternFieldSpec spec;

    // Only used by the Surround spec
    //
    // Stores positions into the pattern string to specify what goes before and
    // after the field value
    size_t before_start = 0;
    size_t before_length = 0;
    size_t after_start = 0;
    size_t after_length = 0;
};

// Every parsing error and its message, shared by PatternFormatter and
// RuntimePatternFormatter. It's a macro since static_assert only accepts
// string literals as messages
#define PAPPER_PARSING_ERRORS                                                 \
    X(UnterminatedBrace, "unterminated '{'")                                  \
    X(UnmatchedClosingBrace, "'}' with no matching opening brace '{'")        \
    X(EmptyField, "empty '{}'")                                               \
    X(UnknownFieldType, "unknown field type")                                 \
    X(InvalidFieldSpec,                                                       \
      "unknown format spec or invalid field/spec combination")                \
    X(InvalidSurroundSpec,                                                    \
      "the spec of a {tags} or {namedfields} field must contain exactly one " \
      "unescaped '*', which marks where the value goes, like {tags: [*]}")    \
    X(InvalidEscape,                                                          \
      "only these characters can be escaped with a backslash in the spec of " \
      "a {tags} or {namedfields} field: \\ : * { }")                          \
    X(InvalidFieldSyntax, "field with invalid syntax")                        \
    X(TooManyFields,                                                          \
      "too many fields (the limit can be raised with the CMake variable "     \
      "PAPPER_MAX_PATTERN_FIELDS)")                                           \
    X(ExceedsMaxFmtStrLen,                                                    \
      "too long when expanded into a format string (the limit can be raised " \
      "with the CMake variable PAPPER_MAX_PATTERN_LENGTH)")

enum class ParsingError
{
    None,
#define X(name, message) name,
    PAPPER_PARSING_ERRORS
#undef X
};

constexpr const char* get_parsing_error_message(const ParsingError error)
{
    switch (error)
    {
    case ParsingError::None:
        return "no error";
#define X(name, message)                                                      \
    case ParsingError::name:                                                  \
        return message;
        PAPPER_PARSING_ERRORS
#undef X
    }
    return "unknown error";
}

constexpr bool validate_custom_color_spec(const std::string_view color_spec)
{
    for (auto name_it : std::views::split(color_spec, ','))
    {
        std::string_view name = { name_it.begin(), name_it.end() };
        if (ColorCode::from_name(name) == "")
        {
            return false;
        }
    }

    return true;
}

// Find the next occurrence of c which isn't escaped with a backslash. Returns
// npos if there is none
constexpr size_t find_unescaped(const std::string_view str, const char c,
                                const size_t start)
{
    for (size_t i = start; i < str.size(); i++)
    {
        if (str[i] == '\\')
        {
            i++; // Skip the escaped character
        }
        else if (str[i] == c)
        {
            return i;
        }
    }

    return std::string_view::npos;
}

// Only some characters may be escaped in the surround spec
constexpr bool validate_escapes(const std::string_view spec)
{
    for (size_t i = 0; i < spec.size(); i++)
    {
        if (spec[i] != '\\')
        {
            continue;
        }

        i++;
        if (i == spec.size()
            || std::string_view{ "\\:*{}" }.find(spec[i])
                   == std::string_view::npos)
        {
            return false;
        }
    }

    return true;
}

// A surround spec must contain exactly one unescaped *, which marks where the
// value goes
constexpr std::optional<ParsingError>
validate_surround_spec(const std::string_view spec)
{
    if (!validate_escapes(spec))
    {
        return ParsingError::InvalidEscape;
    }

    const size_t star_idx = find_unescaped(spec, '*', 0);
    if (star_idx == std::string_view::npos
        || find_unescaped(spec, '*', star_idx + 1) != std::string_view::npos)
    {
        return ParsingError::InvalidSurroundSpec;
    }

    return {};
}

// Given a type name and spec name, get the corresponding PatternField variant
// Optionally returns a ParsingError
constexpr std::optional<ParsingError>
get_and_validate_field(const std::string_view field_name,
                       const std::string_view spec, PatternField& field)
{
    if (field_name == "level")
    {
        field.type = PatternFieldType::Level;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        else if (spec == "padded")
        {
            field.spec = PatternFieldSpec::LevelPadded;
            return {};
        }
        else if (spec == "short")
        {
            field.spec = PatternFieldSpec::LevelShort;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    if (field_name == "tags")
    {
        field.type = PatternFieldType::Tags;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        field.spec = PatternFieldSpec::Surround;
        return validate_surround_spec(spec);
    }
    if (field_name == "namedfields")
    {
        field.type = PatternFieldType::NamedFields;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        field.spec = PatternFieldSpec::Surround;
        return validate_surround_spec(spec);
    }
    else if (field_name == "thread")
    {
        field.type = PatternFieldType::ThreadName;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    else if (field_name == "date")
    {
        field.type = PatternFieldType::Date;
        if (spec == "Ymd-" || spec == "")
        {
            field.spec = PatternFieldSpec::DateYMD;
            return {};
        }
        else if (spec == "mdY-")
        {
            field.spec = PatternFieldSpec::DateMDY;
            return {};
        }
        else if (spec == "Ymd/")
        {
            field.spec = PatternFieldSpec::DateYMDSlash;
            return {};
        }
        else if (spec == "mdY/")
        {
            field.spec = PatternFieldSpec::DateMDYSlash;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    else if (field_name == "time")
    {
        field.type = PatternFieldType::Time;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::TimeHMSus;
            return {};
        }
        else if (spec == "ns")
        {
            field.spec = PatternFieldSpec::TimeNS;
            return {};
        }
        else if (spec == "HMS")
        {
            field.spec = PatternFieldSpec::TimeHMS;
            return {};
        }
        else if (spec == "HMSus")
        {
            field.spec = PatternFieldSpec::TimeHMSus;
            return {};
        }
        else if (spec == "HMSns")
        {
            field.spec = PatternFieldSpec::TimeHMSns;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    else if (field_name == "file")
    {
        field.type = PatternFieldType::File;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::FileNameOnly;
            return {};
        }
        else if (spec == "fullpath")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    else if (field_name == "function")
    {
        field.type = PatternFieldType::Function;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    else if (field_name == "line")
    {
        field.type = PatternFieldType::Line;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    else if (field_name == "message")
    {
        field.type = PatternFieldType::Message;
        if (spec == "")
        {
            field.spec = PatternFieldSpec::None;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }
    else if (field_name == "color" || field_name == "c")
    {
        field.type = PatternFieldType::Color;
        if (spec == "level")
        {
            field.spec = PatternFieldSpec::ColorLevel;
            return {};
        }
        else if (spec == "reset")
        {
            field.spec = PatternFieldSpec::ColorReset;
            return {};
        }
        else if (validate_custom_color_spec(spec))
        {
            field.spec = PatternFieldSpec::ColorCustom;
            return {};
        }
        return ParsingError::InvalidFieldSpec;
    }

    return ParsingError::UnknownFieldType;
}

constexpr bool validate_align_spec(std::string_view align)
{
    char positioning = align[0];
    if (positioning != '<' && positioning != '>' && positioning != '^')
    {
        return false;
    }

    std::string_view width = align.substr(1);
    if (width.size() == 0)
    {
        return false;
    }

    for (char c : width)
    {
        if (c < '0' || c > '9')
        {
            return false;
        }
    }

    return true;
}

struct Pattern
{
    constexpr std::string_view to_string_view() const
    {
        return std::string_view(fmt_str, fmt_str_len);
    }

    ParsingError error = ParsingError::None;

    char fmt_str[PAPPER_MAX_PATTERN_LENGTH];
    size_t fmt_str_len = 0;

    PatternField fields[PAPPER_MAX_PATTERN_FIELDS];
    size_t field_count = 0;
};

// Expand the field into it's representation in the result fmt str.
// For instance, {time:HMSus} will be expanded into {}.{:06}
// Others like {time:HMS} can be expanded into {} and don't need special
// handling
constexpr std::optional<ParsingError>
expand_field(const PatternField field, std::string_view spec_name,
             std::string_view align_spec, const bool drop_color_fields,
             Pattern& result)
{
    // Returns true if the fmt str length max was exceeded, false otherwise
    auto push_to_result = [&](std::string_view str) -> bool {
        for (auto c : str)
        {
            if (result.fmt_str_len >= PAPPER_MAX_PATTERN_LENGTH)
            {
                return true;
            }
            result.fmt_str[result.fmt_str_len++] = c;
        }
        return false;
    };

#define PUSH_AND_RETURN_ON_ERROR(str)                                         \
    if (push_to_result(str))                                                  \
    {                                                                         \
        return ParsingError::ExceedsMaxFmtStrLen;                             \
    }

    if (field.type == PatternFieldType::Time)
    {
        // NOTE: Alignment is not supported for time fields since they can be
        // split into multiple fields, meaning they can't be aligned as one
        if (field.spec == PatternFieldSpec::TimeHMSus)
        {
            PUSH_AND_RETURN_ON_ERROR("{}.{:06}");
        }
        else if (field.spec == PatternFieldSpec::TimeHMSns)
        {
            PUSH_AND_RETURN_ON_ERROR("{}.{:09}");
        }
        else // TimeHMS and TimeNS
        {
            PUSH_AND_RETURN_ON_ERROR("{}");
        }
    }
    else if (field.type == PatternFieldType::Color)
    {
        if (drop_color_fields)
        {
            // Do nothing if drop_color_fields is true
        }
        else if (field.spec == PatternFieldSpec::ColorCustom)
        {
            // Parse the list of comma separated color code names, and push all
            // of them into the result
            for (auto name_it : std::views::split(spec_name, ','))
            {
                std::string_view name = { name_it.begin(), name_it.end() };
                std::string_view code = ColorCode::from_name(name);
                PUSH_AND_RETURN_ON_ERROR(code);
            }
        }
        else if (field.spec == PatternFieldSpec::ColorReset)
        {
            PUSH_AND_RETURN_ON_ERROR(ColorCode::reset);
        }
        else // ColorLevel
        {
            PUSH_AND_RETURN_ON_ERROR("{}");
        }
    }
    else
    {
        // For most fields, other than the ones handled above, simply push
        // empty brackets, optionally with an alignment spec
        if (align_spec.empty())
        {
            PUSH_AND_RETURN_ON_ERROR("{}");
        }
        else
        {
            PUSH_AND_RETURN_ON_ERROR("{:");
            PUSH_AND_RETURN_ON_ERROR(align_spec);
            PUSH_AND_RETURN_ON_ERROR("}");
        }
    }

    return {};
}

// Used at compile time by PatternFormatter and at runtime by
// RuntimePatternFormatter
constexpr Pattern parse_pattern(const std::string_view pattern,
                                const bool ignore_color_fields)
{
    Pattern result{};

    const size_t size = pattern.size();
    size_t i = 0;

    auto push_char = [&result](char c) {
        if (result.fmt_str_len < PAPPER_MAX_PATTERN_LENGTH)
        {
            result.fmt_str[result.fmt_str_len++] = c;
            return false;
        }
        else
        {
            return true;
        }
    };

#define PUSH_CHAR_SAFE(c)                                                     \
    if (push_char(c))                                                         \
    {                                                                         \
        result.error = ParsingError::ExceedsMaxFmtStrLen;                     \
        return result;                                                        \
    }

    while (i < size)
    {
        char c = pattern[i];

        if (c == '{')
        {
            // Check for escape sequence '{{'
            if (i + 1 < size && pattern[i + 1] == '{')
            {
                // Forward escape sequence to fmt::vformat
                PUSH_CHAR_SAFE('{');
                PUSH_CHAR_SAFE('{');
                i += 2;
                continue;
            }

            // Try to find the matching closing bracket
            const size_t bracket_close_idx
                = find_unescaped(pattern, '}', i + 1);
            if (bracket_close_idx == std::string_view::npos)
            {
                result.error = ParsingError::UnterminatedBrace;
                return result;
            }

            const std::string_view field_content
                = pattern.substr(i + 1, bracket_close_idx - i - 1);

            if (field_content.empty())
            {
                result.error = ParsingError::EmptyField;
                return result;
            }

            std::string_view field_name = "";
            std::string_view spec_name = "";
            std::string_view align = "";
            // Split the field into parts separated by :
            size_t part_end = 0;
            for (size_t part_start = 0; part_end != std::string_view::npos;
                 part_start = part_end + 1)
            {
                part_end = find_unescaped(field_content, ':', part_start);
                // substr() stops at the end of the string if part_end is npos
                const std::string_view s
                    = field_content.substr(part_start, part_end - part_start);

                if (s.empty())
                {
                    result.error = ParsingError::InvalidFieldSyntax;
                    return result;
                }

                // Test if the part is an align spec
                if (validate_align_spec(s))
                {
                    align = s;
                    continue;
                }

                if (field_name.empty())
                {
                    field_name = s;
                }
                else if (spec_name.empty())
                {
                    spec_name = s;
                }
                else
                {
                    // Too many field parts
                    result.error = ParsingError::InvalidFieldSyntax;
                    return result;
                }
            }

            PatternField field;
            ParsingError err
                = get_and_validate_field(field_name, spec_name, field)
                      .value_or(ParsingError::None);
            if (err != ParsingError::None)
            {
                result.error = err;
                return result;
            }

            if (field.spec == PatternFieldSpec::Surround)
            {
                const size_t spec_start = spec_name.data() - pattern.data();
                const size_t star_idx = find_unescaped(spec_name, '*', 0);
                field.before_start = spec_start;
                field.before_length = star_idx;
                field.after_start = spec_start + star_idx + 1;
                field.after_length = spec_name.size() - star_idx - 1;
            }

            if (result.field_count >= PAPPER_MAX_PATTERN_FIELDS)
            {
                result.error = ParsingError::TooManyFields;
                return result;
            }

            if (field.type == PatternFieldType::Color)
            {
                // Only ColorLevel fields should be registered as actual fields
                // to be formatted at runtime, ColorReset or ColorCustom are
                // hardcoded into the fmt str when parsing
                if (!ignore_color_fields
                    && field.spec == PatternFieldSpec::ColorLevel)
                {
                    result.fields[result.field_count] = field;
                    result.field_count++;
                }
            }
            else
            {
                // Non-color fields are always registered
                result.fields[result.field_count] = field;
                result.field_count++;
            }

            // Also send ignore_color_fields to expand_field() so it knows when
            // not to place any color information in the fmt str
            err = expand_field(
                      field, spec_name, align, ignore_color_fields, result)
                      .value_or(ParsingError::None);
            if (err != ParsingError::None)
            {
                result.error = err;
                return result;
            }

            i = bracket_close_idx + 1;
            continue;
        }

        if (c == '}')
        {
            // Check for escape sequence '}}' and forward it if found
            if (i + 1 < size && pattern[i + 1] == '}')
            {
                PUSH_CHAR_SAFE('}');
                PUSH_CHAR_SAFE('}');
                i += 2;
                continue;
            }
            result.error = decltype(result.error)::UnmatchedClosingBrace;
            return result;
        }

        PUSH_CHAR_SAFE(c);
        ++i;
    }

    PUSH_CHAR_SAFE('\n');

    return result;
}

// Appends text to out without the escaping backslashes
template <typename OutT>
constexpr void append_unescaped(OutT& out, const std::string_view text)
{
    for (size_t i = 0; i < text.size(); i++)
    {
        if (text[i] == '\\')
        {
            i++;
        }

        out.push_back(text[i]);
    }
}

inline void append_tags(std::string& out, const TagSetView& tags)
{
    bool is_first = true;

    for (const std::string_view name : tags.names())
    {
        if (!is_first)
        {
            out += ' ';
        }

        is_first = false;
        out += '#';
        out += name;
    }
}

inline std::string_view get_file_name(const std::string_view path)
{
    return path.substr(path.find_last_of("/\\") + 1);
}

constexpr std::string_view level_to_name_normal(const LogLevel level)
{
    switch (level)
    {
    case LogLevel::Trace:
        return "TRACE";
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO";
    case LogLevel::Warn:
        return "WARN";
    case LogLevel::Error:
        return "ERROR";
    case LogLevel::Fatal:
        return "FATAL";
    }
    return "UNKNOWN";
}

constexpr std::string_view level_to_name_padded(const LogLevel level)
{
    switch (level)
    {
    case LogLevel::Trace:
        return "TRACE";
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO ";
    case LogLevel::Warn:
        return "WARN ";
    case LogLevel::Error:
        return "ERROR";
    case LogLevel::Fatal:
        return "FATAL";
    }
    return "UNKNOWN";
}

constexpr std::string_view level_to_name_short(const LogLevel level)
{
    switch (level)
    {
    case LogLevel::Trace:
        return "T";
    case LogLevel::Debug:
        return "D";
    case LogLevel::Info:
        return "I";
    case LogLevel::Warn:
        return "W";
    case LogLevel::Error:
        return "E";
    case LogLevel::Fatal:
        return "F";
    }
    return "UNKNOWN";
}

inline std::string_view get_level_color(const ColorConfig& colors,
                                        LogLevel level)
{
    if (level == LogLevel::Trace)
        return colors.trace.color;
    else if (level == LogLevel::Debug)
        return colors.debug.color;
    else if (level == LogLevel::Info)
        return colors.info.color;
    else if (level == LogLevel::Warn)
        return colors.warn.color;
    else if (level == LogLevel::Error)
        return colors.error.color;
    else if (level == LogLevel::Fatal)
        return colors.fatal.color;
    else
        return "";
}

template <StaticString PatternStr>
class PatternFormatter : public Formatter
{
  public:
    void format(const LogEventData& data, std::string& out) const override
    {
        format_impl<false>(
            data,
            out,
            ColorConfig{}, // Dummy config
            std::make_index_sequence<_pattern_w_colors.field_count>{});
    }

    void format_colored(const LogEventData& data, std::string& out,
                        const ColorConfig& colors) const override
    {
        format_impl<true>(
            data,
            out,
            colors,
            std::make_index_sequence<_pattern_w_colors.field_count>{});
    }

  private:
    // Serves the same purpose as FMT_COMPILE but works for string_views and
    // takes UseColors
    template <bool UseColors>
    struct Compiled : fmt::compiled_string
    {
        using char_type = char;
        constexpr explicit operator fmt::string_view() const
        {
            if constexpr (UseColors)
                return _pattern_w_colors.to_string_view();
            else
                return _pattern_wo_colors.to_string_view();
        }
    };

    template <bool UseColors, size_t... I>
    void format_impl(const LogEventData& data, std::string& out,
                     const ColorConfig& colors,
                     std::index_sequence<I...>) const
    {
        constexpr const Pattern& pattern
            = UseColors ? _pattern_w_colors : _pattern_wo_colors;

        auto args = std::tuple_cat(expand_and_process_arg<pattern.fields[I]>(
            get_field<pattern.fields[I]>(data, colors))...);

        std::apply(
            [&out](const auto&... x) {
                fmt::format_to(
                    std::back_inserter(out), Compiled<UseColors>{}, x...);
            },
            args);
    }

    // Note to me in the future: decltype(auto) combined with return ()
    // adds a reference to the returned type, so pattern fields aren't
    // actually copied
    template <PatternField Field>
    static constexpr decltype(auto) get_field(const LogEventData& data,
                                              const ColorConfig& colors)
    {
        if constexpr (Field.type == PatternFieldType::Level)
            return (level_to_name<Field>(data.level));
        else if constexpr (Field.type == PatternFieldType::Tags)
            return (data.tags);
        else if constexpr (Field.type == PatternFieldType::NamedFields)
            return (data.named_fields);
        else if constexpr (Field.type == PatternFieldType::Color)
            return (get_level_color(colors, data.level));
        else if constexpr (Field.type == PatternFieldType::Date)
            return (data.timepoint);
        else if constexpr (Field.type == PatternFieldType::Time)
            return (data.timepoint);
        else if constexpr (Field.type == PatternFieldType::File)
            return (data.filename);
        else if constexpr (Field.type == PatternFieldType::Function)
            return (data.function_name);
        else if constexpr (Field.type == PatternFieldType::Line)
            return (data.linenumber);
        else if constexpr (Field.type == PatternFieldType::Message)
            return (data.message);
        else if constexpr (Field.type == PatternFieldType::ThreadName)
            return (data.thread_name);
        else
            static_assert(sizeof(int) == 0, "field is invalid");
    }

    template <PatternField Field>
    static constexpr std::string_view level_to_name(LogLevel level)
    {

        if constexpr (Field.spec == PatternFieldSpec::LevelPadded)
        {
            return level_to_name_padded(level);
        }
        else if constexpr (Field.spec == PatternFieldSpec::LevelShort)
        {
            return level_to_name_short(level);
        }
        else
        {
            return level_to_name_normal(level);
        }
    }

    // Splits the time into its HMS part and, depending on spec, its
    // microsecond/nanosecond part
    template <PatternField Field>
    static auto process_HMS_time_arg(const TimePoint& timepoint)
    {
        const std::string_view HMS_part
            = get_hms_text<TimeZone::Local>(timepoint);

        if constexpr (Field.spec == PatternFieldSpec::TimeHMS)
        {
            return std::make_tuple(HMS_part);
        }
        else if constexpr (Field.spec == PatternFieldSpec::TimeHMSus)
        {
            return std::make_tuple(
                HMS_part,
                get_subsecond_part<std::chrono::microseconds>(
                    timepoint.in_local_time()));
        }
        else if constexpr (Field.spec == PatternFieldSpec::TimeHMSns)
        {
            return std::make_tuple(
                HMS_part,
                get_subsecond_part<std::chrono::nanoseconds>(
                    timepoint.in_local_time()));
        }
    }

    static consteval DateLayout get_date_layout(const PatternFieldSpec spec)
    {
        switch (spec)
        {
        case PatternFieldSpec::DateYMD:
            return DateLayout::YMD;
        case PatternFieldSpec::DateMDY:
            return DateLayout::MDY;
        case PatternFieldSpec::DateYMDSlash:
            return DateLayout::YMDSlash;
        case PatternFieldSpec::DateMDYSlash:
            return DateLayout::MDYSlash;
        default:
            throw "not a date spec";
        }
    }

    template <PatternField Field>
    static auto process_date_arg(const TimePoint& timepoint)
    {
        return std::make_tuple(
            get_date_text<TimeZone::Local, get_date_layout(Field.spec)>(
                timepoint));
    }

    template <size_t MaxSize>
    struct UnescapedText
    {
        constexpr std::string_view sv() const
        {
            return { data.data(), size };
        }

        constexpr void push_back(const char c)
        {
            data[size++] = c;
        }

        std::array<char, MaxSize> data = {};
        size_t size = 0;
    };

    // Copies a part of the pattern string without the escaping backslashes
    template <size_t Start, size_t Length>
    static consteval UnescapedText<Length> unescape()
    {
        UnescapedText<Length> result;
        append_unescaped(result, { PatternStr.data.data() + Start, Length });
        return result;
    }

    template <size_t Start, size_t Length>
    static constexpr UnescapedText<Length> unescaped_text
        = unescape<Start, Length>();

    // Get the text to output before and after the value of a field which can
    // be empty
    template <PatternField Field>
    static constexpr std::pair<std::string_view, std::string_view>
    get_surrounding_text()
    {
        if constexpr (Field.spec == PatternFieldSpec::Surround)
        {
            return {
                unescaped_text<Field.before_start, Field.before_length>.sv(),
                unescaped_text<Field.after_start, Field.after_length>.sv()
            };
        }
        else // PatternFieldSpec::None
        {
            return { "", "" };
        }
    }

    // Some arguments need to be processed and/or expanded into multiple
    // arguments, which happens here
    template <PatternField Field, typename ArgType>
    static auto expand_and_process_arg(const ArgType& arg)
    {
        if constexpr (Field.type == PatternFieldType::Time)
        {
            if constexpr (Field.spec == PatternFieldSpec::TimeNS)
            {
                // For the NS spec, just return the raw ns timestamp without
                // converting to local time
                return std::make_tuple(
                    arg.utc_time.time_since_epoch().count());
            }
            else
            {
                return process_HMS_time_arg<Field>(arg);
            }
        }
        else if constexpr (Field.type == PatternFieldType::Date)
        {
            return process_date_arg<Field>(arg);
        }
        else if constexpr (Field.type == PatternFieldType::File
                           && Field.spec == PatternFieldSpec::FileNameOnly)
        {
            return std::make_tuple(get_file_name(arg));
        }
        else if constexpr (Field.type == PatternFieldType::Tags
                           || Field.type == PatternFieldType::NamedFields)
        {
            // This can't be a regular static string because it will be
            // destroyed with atexit, while the backend continues to process
            // events
            //
            // It's never destroyed but that's fine
            static std::string& buffer = *(new std::string{});

            buffer.clear();

            if constexpr (Field.type == PatternFieldType::Tags)
            {
                if (arg.n_tags() > 0)
                {
                    constexpr auto surrounding = get_surrounding_text<Field>();

                    buffer += surrounding.first;
                    append_tags(buffer, arg);
                    buffer += surrounding.second;
                }
            }
            else
            {
                if (!arg.empty())
                {
                    constexpr auto surrounding = get_surrounding_text<Field>();

                    buffer += surrounding.first;
                    append_fields<false>(buffer, arg);
                    buffer += surrounding.second;
                }
            }

            return std::make_tuple(std::string_view{ buffer });
        }
        else
        {
            // In most cases nothing needs to be done
            return std::make_tuple(arg);
        }
    }

  private:
    // Parse the pattern twice, the second time dropping all color fields
    static constexpr Pattern _pattern_w_colors
        = parse_pattern({ PatternStr.data.data(), PatternStr.size }, false);
    static constexpr Pattern _pattern_wo_colors
        = parse_pattern({ PatternStr.data.data(), PatternStr.size }, true);

    // Asserts so we get nice error messages
#define X(name, message)                                                      \
    static_assert(_pattern_w_colors.error != ParsingError::name,              \
                  "invalid pattern: " message);
    PAPPER_PARSING_ERRORS
#undef X
};

// Does the same as PatternFormatter but for runtime patterns
class RuntimePatternFormatter : public Formatter
{
  public:
    // Reports an error diagnostic and returns nullptr if the pattern is
    // invalid
    static std::unique_ptr<RuntimePatternFormatter>
    create(const std::string_view pattern)
    {
        try
        {
            const Pattern pattern_w_colors = parse_pattern(pattern, false);
            if (pattern_w_colors.error != ParsingError::None)
            {
                report_invalid(
                    pattern,
                    get_parsing_error_message(pattern_w_colors.error));
                return nullptr;
            }

            const Pattern pattern_wo_colors = parse_pattern(pattern, true);

            std::unique_ptr<RuntimePatternFormatter> formatter{
                new RuntimePatternFormatter{}
            };
            formatter->_fmt_str_w_colors = pattern_w_colors.to_string_view();
            formatter->_fmt_str_wo_colors = pattern_wo_colors.to_string_view();

            for (size_t i = 0; i < pattern_w_colors.field_count; i++)
            {
                const PatternField& parsed = pattern_w_colors.fields[i];
                Field& field = formatter->_fields.emplace_back();
                field.type = parsed.type;
                field.spec = parsed.spec;
                append_unescaped(
                    field.before,
                    pattern.substr(parsed.before_start, parsed.before_length));
                append_unescaped(
                    field.after,
                    pattern.substr(parsed.after_start, parsed.after_length));
            }

            formatter->check_fmt_str();
            return formatter;
        }
        catch (const std::exception& e)
        {
            report_invalid(pattern, e.what());
            return nullptr;
        }
    }

    void format(const LogEventData& data, std::string& out) const override
    {
        format_impl<false>(data, out, ColorConfig{}); // Dummy color config
    }

    void format_colored(const LogEventData& data, std::string& out,
                        const ColorConfig& colors) const override
    {
        format_impl<true>(data, out, colors);
    }

  private:
    using ArgStore = fmt::dynamic_format_arg_store<fmt::format_context>;

    struct Field
    {
        PatternFieldType type;
        PatternFieldSpec spec;

        // Text around the value, used only by the Surround spec
        std::string before;
        std::string after;

        // Buffer for field types that need to be formatted
        mutable std::string buffer;
    };

    RuntimePatternFormatter() = default;

    static void report_invalid(const std::string_view pattern,
                               const char* reason)
    {
        diagnostics::report(papper::diagnostics::DiagnosticLevel::Error,
                            "Invalid pattern: %s. The pattern was \"%.*s\"",
                            reason,
                            static_cast<int>(pattern.size()),
                            pattern.data());
    }

    // Makes a test call to fmt::vformat_to to check if the format string is
    // correct, will throw if not
    void check_fmt_str() const
    {
        ArgStore args;
        for (const Field& field : _fields)
        {
            if (field.type == PatternFieldType::Line)
            {
                args.push_back(uint32_t{ 0 });
            }
            else if (field.spec == PatternFieldSpec::TimeNS)
            {
                args.push_back(int64_t{ 0 });
            }
            else
            {
                args.push_back(std::string_view{});
                if (field.spec == PatternFieldSpec::TimeHMSus
                    || field.spec == PatternFieldSpec::TimeHMSns)
                {
                    args.push_back(int64_t{ 0 });
                }
            }
        }

        std::string out;
        fmt::vformat_to(std::back_inserter(out), _fmt_str_w_colors, args);
    }

    template <bool UseColors>
    void format_impl(const LogEventData& data, std::string& out,
                     const ColorConfig& colors) const
    {
        _args.clear();
        for (const Field& field : _fields)
        {
            push_arg<UseColors>(field, data, colors);
        }

        fmt::vformat_to(std::back_inserter(out),
                        UseColors ? _fmt_str_w_colors : _fmt_str_wo_colors,
                        _args);
    }

    template <bool UseColors>
    void push_arg(const Field& field, const LogEventData& data,
                  const ColorConfig& colors) const
    {
        switch (field.type)
        {
        case PatternFieldType::Level:
            _args.push_back(get_level_name(field.spec, data.level));
            break;
        case PatternFieldType::Tags:
            field.buffer.clear();
            if (data.tags.n_tags() > 0)
            {
                field.buffer += field.before;
                append_tags(field.buffer, data.tags);
                field.buffer += field.after;
            }
            _args.push_back(std::string_view{ field.buffer });
            break;
        case PatternFieldType::NamedFields:
            field.buffer.clear();
            if (!data.named_fields.empty())
            {
                field.buffer += field.before;
                append_fields<false>(field.buffer, data.named_fields);
                field.buffer += field.after;
            }
            _args.push_back(std::string_view{ field.buffer });
            break;
        case PatternFieldType::ThreadName:
            _args.push_back(data.thread_name);
            break;
        case PatternFieldType::Date:
            _args.push_back(get_date(field.spec, data.timepoint));
            break;
        case PatternFieldType::Time:
            push_time_args(field.spec, data.timepoint);
            break;
        case PatternFieldType::File:
            _args.push_back(field.spec == PatternFieldSpec::FileNameOnly
                                ? get_file_name(data.filename)
                                : data.filename);
            break;
        case PatternFieldType::Function:
            _args.push_back(data.function_name);
            break;
        case PatternFieldType::Line:
            _args.push_back(data.linenumber);
            break;
        case PatternFieldType::Message:
            _args.push_back(data.message);
            break;
        case PatternFieldType::Color: {
            if constexpr (UseColors)
            {
                _args.push_back(get_level_color(colors, data.level));
            }
            break;
        }
        }
    }

    void push_time_args(const PatternFieldSpec spec,
                        const TimePoint& timepoint) const
    {
        if (spec == PatternFieldSpec::TimeNS)
        {
            _args.push_back(static_cast<int64_t>(
                timepoint.utc_time.time_since_epoch().count()));
            return;
        }

        _args.push_back(get_hms_text<TimeZone::Local>(timepoint));
        if (spec == PatternFieldSpec::TimeHMSus)
        {
            _args.push_back(get_subsecond_part<std::chrono::microseconds>(
                timepoint.in_local_time()));
        }
        else if (spec == PatternFieldSpec::TimeHMSns)
        {
            _args.push_back(get_subsecond_part<std::chrono::nanoseconds>(
                timepoint.in_local_time()));
        }
    }

    static std::string_view get_level_name(const PatternFieldSpec spec,
                                           const LogLevel level)
    {
        switch (spec)
        {
        case PatternFieldSpec::LevelPadded:
            return level_to_name_padded(level);

        case PatternFieldSpec::LevelShort:
            return level_to_name_short(level);
        default:
            return level_to_name_normal(level);
        }
    }

    static std::string_view get_date(const PatternFieldSpec spec,
                                     const TimePoint& timepoint)
    {
        constexpr TimeZone zone = TimeZone::Local;

        switch (spec)
        {
        case PatternFieldSpec::DateMDY:
            return get_date_text<zone, DateLayout::MDY>(timepoint);
        case PatternFieldSpec::DateYMDSlash:
            return get_date_text<zone, DateLayout::YMDSlash>(timepoint);
        case PatternFieldSpec::DateMDYSlash:
            return get_date_text<zone, DateLayout::MDYSlash>(timepoint);
        default:
            return get_date_text<zone, DateLayout::YMD>(timepoint);
        }
    }

  private:
    std::string _fmt_str_w_colors;
    std::string _fmt_str_wo_colors;
    std::vector<Field> _fields;
    mutable ArgStore _args;
};

}
