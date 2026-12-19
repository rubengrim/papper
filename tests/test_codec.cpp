#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "fmt/format.h"
#include "papper/detail/codec.h"
#include "papper/detail/frontend.h"

using papper::detail::Codec;
using papper::detail::decoded_t;

namespace
{

// String types decode into a view of the encode buffer, so they are copied
// into an owning std::string before the buffer is freed
template <typename T>
using owning_decoded_t
    = std::conditional_t<std::is_same_v<decoded_t<T>, std::string_view>,
                         std::string,
                         decoded_t<T>>;

template <typename T>
owning_decoded_t<T> roundtrip(const T& value)
{
    const size_t size = Codec<T>::encoded_size(value);
    std::vector<std::byte> storage(size);

    std::byte* write = storage.data();
    Codec<T>::encode(write, value, size);
    CHECK(write == storage.data() + storage.size());

    decoded_t<T> decoded{};
    const std::byte* read = storage.data();
    Codec<T>::decode(read, decoded);
    CHECK(read == storage.data() + storage.size());

    return owning_decoded_t<T>(decoded);
}

enum class Color : uint8_t
{
    Red,
    Green
};

struct Point
{
    int x;
    double y;
    bool operator==(const Point&) const = default;
};

} // namespace

// Opt Point in to the memcpy codec
template <>
inline constexpr bool papper::detail::enable_simple_codec<Point> = true;

TEST_CASE("codec: simple types roundtrip")
{
    CHECK(roundtrip(42) == 42);
    CHECK(roundtrip(-1LL) == -1LL);
    CHECK(roundtrip(uint8_t{ 255 }) == 255);
    CHECK(roundtrip(3.25) == 3.25);
    CHECK(roundtrip('x') == 'x');
    CHECK(roundtrip(true) == true);
    CHECK(roundtrip(Color::Green) == Color::Green);

    int target = 0;
    void* ptr = &target;
    CHECK(roundtrip(ptr) == ptr);

    CHECK(roundtrip(std::chrono::milliseconds{ 1500 })
          == std::chrono::milliseconds{ 1500 });
    const auto now = std::chrono::system_clock::now();
    CHECK(roundtrip(now) == now);
}

TEST_CASE("codec: types opted in with enable_simple_codec roundtrip")
{
    CHECK(roundtrip(Point{ 3, -1.5 }) == Point{ 3, -1.5 });
}

TEST_CASE("codec: C-strings roundtrip")
{
    const char* empty = "";
    CHECK(roundtrip(empty) == "");

    const char* hello = "hello";
    CHECK(roundtrip(hello) == "hello");

    char mutable_str[] = "mutable";
    char* mutable_ptr = mutable_str;
    CHECK(roundtrip(mutable_ptr) == "mutable");

    const std::string long_str(10'000, 'z');
    CHECK(roundtrip(long_str.c_str()) == long_str);
}

TEST_CASE("codec: nullptr C-string decodes as empty")
{
    const char* null_str = nullptr;
    CHECK(Codec<const char*>::encoded_size(null_str) == 1);
    CHECK(roundtrip(null_str) == "");
}

TEST_CASE("codec: C-string encoded size is length plus terminator")
{
    const char* str = "abc";
    CHECK(Codec<const char*>::encoded_size(str) == 4);
}

TEST_CASE("codec: decode_and_format decodes a sequence of mixed arguments")
{
    const int i = 7;
    const char* s = "seven";
    const double d = 7.5;

    const size_t i_size = Codec<int>::encoded_size(i);
    const size_t s_size = Codec<const char*>::encoded_size(s);
    const size_t d_size = Codec<double>::encoded_size(d);

    std::vector<std::byte> storage(i_size + s_size + d_size);
    std::byte* write = storage.data();
    Codec<int>::encode(write, i, i_size);
    Codec<const char*>::encode(write, s, s_size);
    Codec<double>::encode(write, d, d_size);

    const std::byte* read = storage.data();

    fmt::memory_buffer formatted;
    static constexpr auto fmt_str = FMT_COMPILE("{} is {} ({})");
    papper::detail::decode_and_format<std::remove_cvref_t<decltype(fmt_str)>,
                                      int,
                                      const char*,
                                      double>(formatted, read);
    CHECK(fmt::to_string(formatted) == "7 is seven (7.5)");
    CHECK(read == storage.data() + storage.size());
}

TEST_CASE("codec: char arrays roundtrip")
{
    CHECK(roundtrip("hello") == "hello");
    CHECK(roundtrip("") == "");

    char mutable_arr[] = "mutable";
    CHECK(roundtrip(mutable_arr) == "mutable");

    const char const_arr[] = "const";
    CHECK(roundtrip(const_arr) == "const");
}

TEST_CASE("codec: char array shorter string only encodes up to terminator")
{
    char buf[16] = "abc";
    CHECK(Codec<char[16]>::encoded_size(buf) == 4);
    CHECK(roundtrip(buf) == "abc");

    char empty[8] = "";
    CHECK(Codec<char[8]>::encoded_size(empty) == 1);
    CHECK(roundtrip(empty) == "");
}

TEST_CASE("codec: char array without terminator keeps all characters")
{
    const char unterminated[3] = { 'a', 'b', 'c' };
    CHECK(Codec<char[3]>::encoded_size(unterminated) == 4);
    CHECK(roundtrip(unterminated) == "abc");
}

TEST_CASE("codec: char array codec is not used for non-array types")
{
    // A plain char must still go through the simple memcpy codec
    CHECK(std::is_same_v<decoded_t<char>, char>);
    CHECK(Codec<char>::encoded_size('x') == sizeof(char));
}

TEST_CASE("codec: std::string roundtrip")
{
    CHECK(roundtrip(std::string{}) == "");
    CHECK(roundtrip(std::string{ "hello" }) == "hello");

    const std::string const_str = "const";
    CHECK(roundtrip(const_str) == "const");

    const std::string long_str(10'000, 'z');
    CHECK(roundtrip(long_str) == long_str);
}

TEST_CASE("codec: std::string keeps embedded null characters")
{
    using namespace std::string_literals;
    const std::string with_nulls = "a\0b\0c"s;
    REQUIRE(with_nulls.size() == 5);
    CHECK(roundtrip(with_nulls) == with_nulls);
}

TEST_CASE("codec: std::string encoded size is length prefix plus length")
{
    const std::string str = "abc";
    CHECK(Codec<std::string>::encoded_size(str) == sizeof(uint32_t) + 3);
    CHECK(Codec<std::string>::encoded_size(std::string{})
          == sizeof(uint32_t));
}

TEST_CASE("codec: std::string_view roundtrip")
{
    CHECK(roundtrip(std::string_view{}) == "");
    CHECK(roundtrip(std::string_view{ "hello" }) == "hello");

    using namespace std::string_view_literals;
    CHECK(roundtrip("a\0b"sv) == std::string{ "a\0b", 3 });
}

TEST_CASE("codec: std::string_view that is not null terminated")
{
    const std::string_view full = "hello world";
    const std::string_view head = full.substr(0, 5);
    CHECK(Codec<std::string_view>::encoded_size(head)
          == sizeof(uint32_t) + 5);
    CHECK(roundtrip(head) == "hello");
    CHECK(roundtrip(full.substr(6)) == "world");
}

TEST_CASE("codec: decode_and_format with string types")
{
    const std::string str = "string";
    const std::string_view view = std::string_view{ "view!" }.substr(0, 4);
    const char arr[] = "array";
    const int i = 3;

    const size_t str_size = Codec<std::string>::encoded_size(str);
    const size_t view_size = Codec<std::string_view>::encoded_size(view);
    const size_t arr_size = Codec<char[6]>::encoded_size(arr);
    const size_t i_size = Codec<int>::encoded_size(i);

    std::vector<std::byte> storage(str_size + view_size + arr_size + i_size);
    std::byte* write = storage.data();
    Codec<std::string>::encode(write, str, str_size);
    Codec<std::string_view>::encode(write, view, view_size);
    Codec<char[6]>::encode(write, arr, arr_size);
    Codec<int>::encode(write, i, i_size);
    CHECK(write == storage.data() + storage.size());

    const std::byte* read = storage.data();

    fmt::memory_buffer formatted;
    static constexpr auto fmt_str = FMT_COMPILE("{} {} {} {}");
    papper::detail::decode_and_format<std::remove_cvref_t<decltype(fmt_str)>,
                                      std::string,
                                      std::string_view,
                                      char[6],
                                      int>(formatted, read);
    CHECK(fmt::to_string(formatted) == "string view array 3");
    CHECK(read == storage.data() + storage.size());
}
