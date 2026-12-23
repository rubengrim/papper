#pragma once

#include <cstring>
#include <string_view>
#include <variant>

#include "papper/codec.h"

/* A field is encoded to the queue as a NamedFieldArg, decoded to a
 * DecodedNamedFieldArg (since the value can not be a const& anymore), and
 * finally type erased and converted to a NamedField which holds an
 * std::variant. A field value of type T which is not one of the types held by
 * the variant is formatted into a string on the backend */

namespace papper::detail
{

template <typename T>
struct NamedFieldArg
{
    const char* name;
    const T& value;
};

template <typename T>
struct DecodedNamedFieldArg
{
    std::string_view name;
    T value;
};

}

namespace papper
{

struct NamedField
{
    std::string_view name;
    std::variant<bool, char, double, int64_t, uint64_t, std::string_view>
        value;
};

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

}
