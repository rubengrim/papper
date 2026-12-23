#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>

namespace papper::detail
{

inline size_t get_str_len(const char* str)
{
    if (str == nullptr)
    {
        return 0;
    }

    return std::strlen(str);
}

inline size_t get_str_len_bounded(const char* str, const uint32_t max_length)
{
    if (str == nullptr)
    {
        return 0;
    }

    const char* end = (const char*)std::memchr(str, '\0', max_length);

    if (end == nullptr)
    {
        return max_length;
    }
    else
    {
        return (size_t)(end - str);
    }
}

template <typename T>
inline constexpr bool is_duration_v = false;
template <typename R, typename P>
inline constexpr bool is_duration_v<std::chrono::duration<R, P> > = true;

template <typename T>
inline constexpr bool is_time_point_v = false;
template <typename C, typename D>
inline constexpr bool is_time_point_v<std::chrono::time_point<C, D> > = true;

}

namespace papper
{

template <typename T>
inline constexpr bool enable_simple_codec = false;

// Arithmetics, enums, void pointers, and chrono durations/time points can be
// encoded by a simple memcpy
// Any additional types that should take this path can specialize
// enable_simple_codec with true
template <typename T>
concept CanUseSimpleEncoding
    = (std::is_arithmetic_v<T> || std::is_enum_v<T> || std::same_as<T, void*>
       || std::same_as<T, const void*> || detail::is_duration_v<T>
       || detail::is_time_point_v<T> || enable_simple_codec<T>)
      && std::is_trivially_copyable_v<T>;

/*
 * Base template for Codec that handles every type satisfying
 * CanUseSimpleEncoding
 */
template <typename ArgT>
struct Codec
{
    static_assert(CanUseSimpleEncoding<ArgT>,
                  "papper does not define a codec for this type");
    using DecodedT = ArgT;

    static size_t encoded_size(const ArgT&)
    {
        return sizeof(ArgT);
    }

    static void encode(std::byte*& buffer, const ArgT& value,
                       const size_t size)
    {
        std::memcpy(buffer, &value, size);
        buffer += size;
    }

    static void decode(const std::byte*& buffer, DecodedT& value)
    {
        std::memcpy(&value, buffer, sizeof(ArgT));
        buffer += sizeof(ArgT);
    }
};

/*
 * C-string
 */
template <typename ArgT>
    requires std::is_same_v<ArgT, const char*>
    || std::is_same_v<ArgT, char*> struct Codec<ArgT>
{
    using DecodedT = std::string_view;

    static size_t encoded_size(const ArgT& value)
    {
        return detail::get_str_len(value) + 1;
    }

    static void encode(std::byte*& buffer, const ArgT& value,
                       const size_t size)
    {
        // If not nullptr, copy the string content excluding end marker
        if (value != nullptr)
        {
            std::memcpy(buffer, value, size - 1);
        }

        // In all cases, even when nullptr, append \0
        buffer[size - 1] = (std::byte)'\0';

        buffer += size;
    }

    static void decode(const std::byte*& buffer, DecodedT& value)
    {
        const char* str = reinterpret_cast<const char*>(buffer);
        const size_t len = detail::get_str_len(str) + 1;
        buffer += len;
        value = std::string_view{ str, len - 1 };
    }
};

/*
 * char[N]
 */
template <typename ArgT>
requires std::is_array_v<ArgT>&& std::is_same_v<
    std::remove_cvref_t<std::remove_extent_t<ArgT> >, char> struct Codec<ArgT>
{
    constexpr static size_t N = std::extent_v<ArgT>;

    using DecodedT = std::string_view;

    static size_t encoded_size(const ArgT& value)
    {
        // Add 1 because get_str_len_bounded() does not count the \0, even for
        // char arrays
        return detail::get_str_len_bounded(value, N) + 1;
    }

    static void encode(std::byte*& buffer, const ArgT& value,
                       const size_t size)
    {
        if (size > N)
        {
            // The array does not contain \0
            std::memcpy(buffer, value, N);
            buffer[N] = (std::byte)'\n';
        }
        else
        {
            std::memcpy(buffer, value, size);
        }

        buffer += size;
    }

    static void decode(const std::byte*& buffer, DecodedT& value)
    {
        const char* str = reinterpret_cast<const char*>(buffer);
        const size_t len = detail::get_str_len_bounded(str, N) + 1;
        buffer += len;
        value = std::string_view{ str, len - 1 };
    }
};

/*
 * std::string, std::string_view
 */
template <typename ArgT>
    requires std::is_same_v<std::remove_cv_t<ArgT>, std::string>
    || std::is_same_v<std::remove_cv_t<ArgT>,
                      std::string_view> struct Codec<ArgT>
{
    using DecodedT = std::string_view;

    static size_t encoded_size(const ArgT& value)
    {
        return sizeof(uint32_t) + value.length();
    }

    static void encode(std::byte*& buffer, const ArgT& value, const size_t)
    {
        const uint32_t len = (uint32_t)value.length();
        std::memcpy(buffer, &len, sizeof(uint32_t));
        buffer += sizeof(uint32_t);
        if (len > 0) [[likely]]
        {
            std::memcpy(buffer, value.data(), len);
        }
        buffer += len;
    }

    static void decode(const std::byte*& buffer, DecodedT& value)
    {
        uint32_t len;
        std::memcpy(&len, buffer, sizeof(uint32_t));
        buffer += sizeof(uint32_t);
        const char* str = reinterpret_cast<const char*>(buffer);
        value = std::string_view{ str, len };
        buffer += len;
    }
};

}
