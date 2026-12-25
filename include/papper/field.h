#pragma once

#include <cstring>
#include <span>
#include <string_view>
#include <variant>

#include "papper/codec.h"
#include "papper/string_helpers.h"

/* A field is encoded to the queue as a NamedFieldArg, decoded to a
 * DecodedNamedFieldArg, and finally type erased and converted to a NamedField
 * which holds an std::variant. A field value of type T which is not one of the
 * types held by the variant is formatted into a string on the backend */

namespace papper::detail
{

template <typename T>
struct NamedFieldArg
{
    const char* name;
    const T& value;
};

// When decoding a NamedFieldArg the value can't be a reference anymore, thus
// it is decoded to this type Also the name is decoded to a string_view for
// convenience
template <typename T>
struct DecodedNamedFieldArg
{
    std::string_view name;
    T value;
};

}

namespace papper
{

// Util for creating a NamedFieldArg
template <typename T>
detail::NamedFieldArg<T> field(const char* name, const T& value)
{
    return detail::NamedFieldArg{ name, value };
}

template <typename T>
struct Codec<detail::NamedFieldArg<T>>
{
    using DecodedT = detail::DecodedNamedFieldArg<typename Codec<T>::DecodedT>;

    static size_t encoded_size(const detail::NamedFieldArg<T>& value)
    {
        return sizeof(const char*) + Codec<T>::encoded_size(value.value);
    }

    static void encode(std::byte*& buffer,
                       const detail::NamedFieldArg<T>& value,
                       const size_t size)
    {
        std::memcpy(buffer, &value.name, sizeof(const char*));
        buffer += sizeof(const char*);
        Codec<T>::encode(buffer, value.value, size - sizeof(const char*));
    }

    static void decode(const std::byte*& buffer, DecodedT& value)
    {
        const char* str;
        std::memcpy(&str, buffer, sizeof(const char*));
        buffer += sizeof(const char*);
        const size_t len = detail::get_str_len(str);
        value.name = std::string_view{ str, len };

        Codec<T>::decode(buffer, value.value);
    }
};

struct NamedField
{
    std::string_view name;
    std::variant<bool, char, float, double, int64_t, uint64_t,
                 std::string_view>
        value;
};

/* Formatting functions for NamedField */

inline void
append_field_value(std::string& out, const NamedField& field,
                   const std::optional<std::string_view> non_finite_marker
                   = {})
{
    std::visit(
        [&out, &non_finite_marker](const auto& value) {
            using T = std::remove_cvref_t<decltype(value)>;
            if constexpr (std::is_same_v<T, std::string_view>)
            {
                append_escaped_and_quoted(out, value);
            }
            else if constexpr (std::is_same_v<T, char>)
            {
                append_escaped_and_quoted(out, std::string_view{ &value, 1 });
            }
            else if constexpr (std::is_same_v<T, double>
                               || std::is_same_v<T, float>)
            {
                append_floating_point(out, value, non_finite_marker);
            }
            else
            {
                fmt::format_to(
                    std::back_inserter(out), FMT_COMPILE("{}"), value);
            }
        },
        field.value);
}

template <bool Compact = true>
inline void
append_fields(std::string& out, const std::span<const NamedField> fields,
              const std::optional<std::string_view> non_finite_marker = {})
{
    bool is_first = true;
    for (const NamedField& field : fields)
    {
        if (!is_first)
        {
            if constexpr (Compact)
            {
                out += ",";
            }
            else
            {

                out += ", ";
            }
        }
        is_first = false;

        // Key
        out += '"';
        append_escaped(out, field.name);
        if constexpr (Compact)
        {
            out += "\":";
        }
        else
        {
            out += "\": ";
        }

        // Value
        append_field_value(out, field, non_finite_marker);
    }
}

}
