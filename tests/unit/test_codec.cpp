#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "papper/codec.h"
#include "papper/detail/control_event.h"
#include "papper/detail/event.h"
#include "papper/detail/static_ref.h"

using papper::Codec;

namespace
{

// Encodes a value with its codec into a fresh buffer, checks that the encode
// advanced the buffer pointer by exactly encoded_size(), and returns the
// buffer
template <typename T>
std::vector<std::byte> encode(const T& value)
{
    const size_t size = Codec<T>::encoded_size(value);
    // Some slack after the encoded data to detect overruns
    std::vector<std::byte> buffer(size + 16, std::byte{ 0xAB });

    std::byte* ptr = buffer.data();
    Codec<T>::encode(ptr, value, size);
    CHECK(ptr == buffer.data() + size);

    for (size_t i = size; i < buffer.size(); i++)
    {
        CHECK(buffer[i] == std::byte{ 0xAB });
    }

    buffer.resize(size);
    return buffer;
}

// Decodes a value from the buffer, checking that the decode consumed the
// whole buffer
template <typename T>
typename Codec<T>::DecodedT decode(const std::vector<std::byte>& buffer)
{
    typename Codec<T>::DecodedT value{};
    const std::byte* ptr = buffer.data();
    Codec<T>::decode(ptr, value);
    CHECK(ptr == buffer.data() + buffer.size());
    return value;
}

// Encodes and decodes a value. Decoded string views point into the encoding
// buffer, so those are copied into an owning std::string before returning
template <typename T>
auto round_trip(const T& value)
{
    const std::vector<std::byte> buffer = encode<T>(value);
    auto decoded = decode<T>(buffer);
    if constexpr (std::is_same_v<decltype(decoded), std::string_view>)
    {
        return std::string{ decoded };
    }
    else
    {
        return decoded;
    }
}

enum UnscopedEnum
{
    A,
    B,
    C = 1000,
};

enum class ScopedEnum : uint8_t
{
    X,
    Y = 200,
};

struct CustomTrivial
{
    int a;
    double b;
    char c;

    bool operator==(const CustomTrivial&) const = default;
};

} // namespace

// Opt in to the memcpy codec for a custom trivially copyable type
template <>
inline constexpr bool papper::enable_simple_codec<CustomTrivial> = true;

TEST_SUITE("Codec")
{

TEST_CASE("simple encoding concept")
{
    static_assert(papper::CanUseSimpleEncoding<int>);
    static_assert(papper::CanUseSimpleEncoding<uint64_t>);
    static_assert(papper::CanUseSimpleEncoding<double>);
    static_assert(papper::CanUseSimpleEncoding<bool>);
    static_assert(papper::CanUseSimpleEncoding<char>);
    static_assert(papper::CanUseSimpleEncoding<UnscopedEnum>);
    static_assert(papper::CanUseSimpleEncoding<ScopedEnum>);
    static_assert(papper::CanUseSimpleEncoding<void*>);
    static_assert(papper::CanUseSimpleEncoding<const void*>);
    static_assert(papper::CanUseSimpleEncoding<std::chrono::milliseconds>);
    static_assert(papper::CanUseSimpleEncoding<std::chrono::duration<double>>);
    static_assert(papper::CanUseSimpleEncoding<
                  std::chrono::system_clock::time_point>);
    static_assert(papper::CanUseSimpleEncoding<CustomTrivial>);
    static_assert(
        papper::CanUseSimpleEncoding<papper::detail::ControlEvent>);

    // Not simply encodable
    static_assert(!papper::CanUseSimpleEncoding<int*>);
    static_assert(!papper::CanUseSimpleEncoding<std::string>);
    static_assert(!papper::CanUseSimpleEncoding<std::string_view>);
    static_assert(!papper::CanUseSimpleEncoding<const char*>);
}

TEST_CASE("arithmetic types round trip")
{
    CHECK(round_trip<int>(-12345) == -12345);
    CHECK(round_trip<unsigned>(4000000000u) == 4000000000u);
    CHECK(round_trip<int8_t>(-128) == -128);
    CHECK(round_trip<uint16_t>(65535) == 65535);
    CHECK(round_trip<int64_t>(INT64_MIN) == INT64_MIN);
    CHECK(round_trip<uint64_t>(UINT64_MAX) == UINT64_MAX);
    CHECK(round_trip<float>(3.5f) == 3.5f);
    CHECK(round_trip<double>(-1.0e300) == -1.0e300);
    CHECK(round_trip<bool>(true) == true);
    CHECK(round_trip<bool>(false) == false);
    CHECK(round_trip<char>('z') == 'z');

    CHECK(Codec<int>::encoded_size(0) == sizeof(int));
    CHECK(Codec<double>::encoded_size(0) == sizeof(double));
    CHECK(Codec<char>::encoded_size('a') == 1);
}

TEST_CASE("enums round trip")
{
    CHECK(round_trip(UnscopedEnum::C) == UnscopedEnum::C);
    CHECK(round_trip(ScopedEnum::Y) == ScopedEnum::Y);
    CHECK(Codec<ScopedEnum>::encoded_size(ScopedEnum::X) == 1);
}

TEST_CASE("void pointers round trip")
{
    int x = 0;
    void* p = &x;
    const void* cp = &x;
    CHECK(round_trip(p) == p);
    CHECK(round_trip(cp) == cp);
    CHECK(round_trip<void*>(nullptr) == nullptr);
}

TEST_CASE("chrono durations and time points round trip")
{
    using namespace std::chrono;
    CHECK(round_trip(milliseconds(1234)) == milliseconds(1234));
    CHECK(round_trip(nanoseconds(-5)) == nanoseconds(-5));
    CHECK(round_trip(duration<double>(2.5)) == duration<double>(2.5));

    const auto now = system_clock::now();
    CHECK(round_trip(now) == now);
    const auto steady = steady_clock::now();
    CHECK(round_trip(steady) == steady);
}

TEST_CASE("custom type with enable_simple_codec round trips")
{
    const CustomTrivial value{ 7, 1.25, 'q' };
    CHECK(round_trip(value) == value);
    CHECK(Codec<CustomTrivial>::encoded_size(value) == sizeof(CustomTrivial));
}

TEST_CASE("C strings")
{
    SUBCASE("const char*")
    {
        const char* str = "hello world";
        CHECK(Codec<const char*>::encoded_size(str) == 12);
        auto buffer = encode(str);
        // The string is copied, including a terminator
        CHECK(buffer.back() == std::byte{ '\0' });
        CHECK(decode<const char*>(buffer) == "hello world");
    }

    SUBCASE("char*")
    {
        char str[] = "mutable";
        char* ptr = str;
        auto buffer = encode(ptr);
        // Changing the source after encoding doesn't affect the copy
        str[0] = 'X';
        CHECK(decode<char*>(buffer) == "mutable");
    }

    SUBCASE("empty string")
    {
        const char* str = "";
        CHECK(Codec<const char*>::encoded_size(str) == 1);
        CHECK(round_trip(str) == "");
    }

    SUBCASE("nullptr is encoded as an empty string")
    {
        const char* str = nullptr;
        CHECK(Codec<const char*>::encoded_size(str) == 1);
        CHECK(round_trip(str) == "");
    }

    SUBCASE("decoded type is string_view")
    {
        static_assert(std::is_same_v<Codec<const char*>::DecodedT,
                                     std::string_view>);
        static_assert(
            std::is_same_v<Codec<char*>::DecodedT, std::string_view>);
    }
}

TEST_CASE("char arrays")
{
    SUBCASE("null terminated array")
    {
        const char arr[16] = "abc";
        // Only up to and including the terminator is encoded
        CHECK(Codec<const char[16]>::encoded_size(arr) == 4);
        CHECK(round_trip<const char[16]>(arr) == "abc");
    }

    SUBCASE("array filled exactly up to the terminator")
    {
        const char arr[4] = "abc";
        CHECK(Codec<const char[4]>::encoded_size(arr) == 4);
        CHECK(round_trip<const char[4]>(arr) == "abc");
    }

    SUBCASE("array without a terminator")
    {
        const char arr[4] = { 'a', 'b', 'c', 'd' };
        CHECK(Codec<const char[4]>::encoded_size(arr) == 5);
        CHECK(round_trip<const char[4]>(arr) == "abcd");
    }

    SUBCASE("empty array string")
    {
        const char arr[8] = "";
        CHECK(Codec<const char[8]>::encoded_size(arr) == 1);
        CHECK(round_trip<const char[8]>(arr) == "");
    }

    SUBCASE("non-const array")
    {
        char arr[8] = "xyz";
        CHECK(round_trip<char[8]>(arr) == "xyz");
    }
}

TEST_CASE("std::string and std::string_view")
{
    SUBCASE("std::string")
    {
        const std::string str = "a std::string";
        CHECK(Codec<std::string>::encoded_size(str)
              == sizeof(uint32_t) + str.size());
        CHECK(round_trip(str) == str);
    }

    SUBCASE("std::string_view")
    {
        const std::string_view sv = "a string_view";
        CHECK(Codec<std::string_view>::encoded_size(sv)
              == sizeof(uint32_t) + sv.size());
        CHECK(round_trip(sv) == sv);
    }

    SUBCASE("string_view into the middle of a string is not over-read")
    {
        const std::string backing = "0123456789";
        const std::string_view sv{ backing.data() + 2, 3 };
        CHECK(round_trip(sv) == "234");
    }

    SUBCASE("empty strings")
    {
        CHECK(round_trip(std::string{}) == "");
        CHECK(round_trip(std::string_view{}) == "");
        CHECK(Codec<std::string>::encoded_size(std::string{})
              == sizeof(uint32_t));
    }

    SUBCASE("embedded null characters are preserved")
    {
        const std::string str{ "ab\0cd", 5 };
        const std::string decoded = round_trip(str);
        CHECK(decoded.size() == 5);
        CHECK(decoded == str);
    }

    SUBCASE("large string")
    {
        const std::string str(100000, 'x');
        CHECK(round_trip(str) == str);
    }
}

TEST_CASE("StaticDataRef only encodes the pointer")
{
    using papper::detail::StaticDataRef;

    static const int value = 42;
    StaticDataRef<const int> ref{ &value };
    CHECK(Codec<StaticDataRef<const int>>::encoded_size(ref)
          == sizeof(void*));
    const int* decoded = round_trip(ref);
    CHECK(decoded == &value);

    static const std::string str = "static";
    StaticDataRef str_ref{ str };
    static_assert(std::is_same_v<decltype(str_ref), StaticDataRef<const char>>);
    CHECK(round_trip(str_ref) == str.c_str());

    StaticDataRef<const int> null_ref;
    CHECK(round_trip(null_ref) == nullptr);
}

TEST_CASE("EventHeader decodes the field by field encoding")
{
    using papper::detail::CallSiteStaticData;
    using papper::detail::EventHeader;

    static constexpr papper::detail::SizedTagSet<0> no_tags{
        papper::TagSet{}
    };
    static constexpr CallSiteStaticData static_data{
        .level = papper::LogLevel::Info,
        .tags = no_tags.get_view(),
        .decoding_fn = nullptr,
        .location = {},
    };

    // The frontend encodes the header element by element
    std::vector<std::byte> buffer(sizeof(EventHeader));
    std::byte* ptr = buffer.data();
    Codec<const void*>::encode(ptr, &static_data, sizeof(void*));
    Codec<uint64_t>::encode(ptr, 123456789ull, sizeof(uint64_t));
    Codec<size_t>::encode(ptr, 77, sizeof(size_t));
    CHECK(ptr == buffer.data() + buffer.size());

    const EventHeader header = decode<EventHeader>(buffer);
    CHECK(header.static_data == &static_data);
    CHECK(header.timestamp == 123456789ull);
    CHECK(header.payload_size == 77);
}

TEST_CASE("multiple values encoded back to back decode in order")
{
    const std::string s = "second";
    const char* c = "third";
    const double d = 4.5;

    const size_t total = Codec<int>::encoded_size(1)
                         + Codec<std::string>::encoded_size(s)
                         + Codec<const char*>::encoded_size(c)
                         + Codec<double>::encoded_size(d);

    std::vector<std::byte> buffer(total);
    std::byte* w = buffer.data();
    Codec<int>::encode(w, 1, Codec<int>::encoded_size(1));
    Codec<std::string>::encode(w, s, Codec<std::string>::encoded_size(s));
    Codec<const char*>::encode(w, c, Codec<const char*>::encoded_size(c));
    Codec<double>::encode(w, d, Codec<double>::encoded_size(d));
    CHECK(w == buffer.data() + total);

    const std::byte* r = buffer.data();
    int out_i;
    std::string_view out_s;
    std::string_view out_c;
    double out_d;
    Codec<int>::decode(r, out_i);
    Codec<std::string>::decode(r, out_s);
    Codec<const char*>::decode(r, out_c);
    Codec<double>::decode(r, out_d);
    CHECK(r == buffer.data() + total);

    CHECK(out_i == 1);
    CHECK(out_s == "second");
    CHECK(out_c == "third");
    CHECK(out_d == 4.5);
}

} // TEST_SUITE("Codec")
