#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/chrono.h>

#include "papper/codec.h"
#include "papper/detail/control_event.h"
#include "papper/detail/event.h"
#include "papper/detail/frontend.h"
#include "papper/diagnostics.h"

using namespace papper;
using namespace papper::detail;

namespace
{

// Encodes the values back to back the same way push_log_event() does
template <typename... Args>
std::vector<std::byte> encode_args(const Args&... args)
{
    const size_t total = (size_t{ 0 } + ... + Codec<Args>::encoded_size(args));
    std::vector<std::byte> buffer(total);
    std::byte* ptr = buffer.data();
    (Codec<Args>::encode(ptr, args, Codec<Args>::encoded_size(args)), ...);
    return buffer;
}

// Encodes the args, decodes and formats them with fmt string `CompiledFmt`,
// and checks that all bytes were consumed
template <typename CompiledFmt, typename... Args>
std::string decode_and_format_args(CompiledFmt, const Args&... args)
{
    const std::vector<std::byte> buffer = encode_args(args...);
    const std::byte* ptr = buffer.data();
    std::string out;
    std::string field_buffer;
    std::span<NamedField> fields;
    decode_and_format<CompiledFmt, Args...>(out, field_buffer, fields, ptr);
    CHECK(fields.empty());
    CHECK(ptr == buffer.data() + buffer.size());
    return out;
}

// Returns the message and the named fields as text, separated by a |
template <typename... Args>
std::string decode_named_fields(const Args&... args)
{
    const std::vector<std::byte> buffer = encode_args(args...);
    const std::byte* ptr = buffer.data();
    std::string out;
    std::string field_buffer;
    std::span<NamedField> fields;
    constexpr auto fmt_str = PAPPER_COMPILE_STRING("{}");
    decode_and_format<std::remove_const_t<decltype(fmt_str)>, Args...>(
        out, field_buffer, fields, ptr);
    CHECK(ptr == buffer.data() + buffer.size());
    out += '|';
    append_fields<false>(out, fields);
    return out;
}

std::vector<std::string> warnings;

void capture_handler(papper::diagnostics::DiagnosticLevel level,
                     const char* msg) noexcept
{
    if (level == papper::diagnostics::DiagnosticLevel::Warning)
    {
        warnings.push_back(msg);
    }
}

} // namespace

TEST_SUITE("Frontend")
{

    TEST_CASE("decode_and_format formats decoded arguments")
    {
        SUBCASE("no arguments")
        {
            CHECK(decode_and_format_args(PAPPER_COMPILE_STRING("no args"))
                  == "no args");
        }

        SUBCASE("arithmetic arguments")
        {
            CHECK(decode_and_format_args(
                      PAPPER_COMPILE_STRING("{} {} {} {}"), 1, -2.5, true, 'c')
                  == "1 -2.5 true c");
        }

        SUBCASE("format specs")
        {
            CHECK(
                decode_and_format_args(
                    PAPPER_COMPILE_STRING("[{:>5}] [{:.3f}] [{:#x}] [{:08b}]"),
                    42,
                    3.14159,
                    255,
                    5)
                == "[   42] [3.142] [0xff] [00000101]");
        }

        SUBCASE("string arguments")
        {
            const char* cstr = "cstr";
            const std::string str = "string";
            const std::string_view sv = "view";
            CHECK(decode_and_format_args(
                      PAPPER_COMPILE_STRING("{}|{}|{}"), cstr, str, sv)
                  == "cstr|string|view");
        }

        SUBCASE("positional arguments")
        {
            CHECK(decode_and_format_args(
                      PAPPER_COMPILE_STRING("{1} {0} {1}"), 1, 2)
                  == "2 1 2");
        }

        SUBCASE("chrono durations")
        {
            CHECK(decode_and_format_args(PAPPER_COMPILE_STRING("{}"),
                                         std::chrono::milliseconds(15))
                  == "15ms");
        }

        SUBCASE("output is appended")
        {
            const std::vector<std::byte> buffer = encode_args(7);
            const std::byte* ptr = buffer.data();
            std::string out = "x=";
            std::string field_buffer;
            std::span<NamedField> fields;
            // GCC doesn't allow PAPPER_COMPILE_STRING directly inside decltype
            constexpr auto fmt_str = PAPPER_COMPILE_STRING("{}");
            decode_and_format<std::remove_const_t<decltype(fmt_str)>, int>(
                out, field_buffer, fields, ptr);
            CHECK(out == "x=7");
        }
    }

    TEST_CASE("decode_and_format converts named fields")
    {
        using namespace std::chrono_literals;
        const std::string str = "hello";

        // Enough text for the formatting buffer to be reallocated in between
        // fields
        CHECK(decode_named_fields(8,
                                  field("i", 1),
                                  field("a", 250ms),
                                  field("c", 'x'),
                                  field("b", 123456789123456ms),
                                  field("s", str),
                                  field("d", 123456789123457ms))
              == R"(8|"i": 1, "a": "250ms", "c": "x", )"
                 R"("b": "123456789123456ms", "s": "hello", )"
                 R"("d": "123456789123457ms")");
        CHECK(decode_named_fields(8) == "8|");
    }

    TEST_CASE("get_decoding_fn selects arguments based on whether tags are "
              "passed")
    {
        constexpr auto fmt_str = PAPPER_COMPILE_STRING("{} {}");
        using Fmt = std::remove_const_t<decltype(fmt_str)>;

        // Without tags every argument is a format argument
        using NoTags = decltype(get_decoding_fn<false>(
            fmt_str, std::declval<int>(), std::declval<const std::string&>()));
        static_assert(
            std::is_same_v<NoTags, DecodingFunction<Fmt, int, std::string>>);

        // With tags the first argument is the tags, not a format argument
        using WithTags
            = decltype(get_decoding_fn<true>(fmt_str,
                                             std::declval<const char*>(),
                                             std::declval<int&>(),
                                             std::declval<double&&>()));
        static_assert(
            std::is_same_v<WithTags, DecodingFunction<Fmt, int, double>>);

        using NoArgs = decltype(get_decoding_fn<false>(fmt_str));
        static_assert(std::is_same_v<NoArgs, DecodingFunction<Fmt>>);
    }

    TEST_CASE("tag detection helpers")
    {
        static constexpr Tag tag{ "tag" };
        static_assert(is_tags_v<Tag>);
        static_assert(is_tags_v<const Tag&>);
        static_assert(is_tags_v<TagSet>);
        static_assert(is_tags_v<const TagSet&>);
        static_assert(!is_tags_v<const char*>);
        static_assert(!is_tags_v<std::string_view>);

        constexpr TagSet from_tag
            = get_tag_set<true>([]() -> const Tag& { return tag; });
        static_assert(from_tag.n_tags() == 1);
        static constexpr SizedTagSet<from_tag.n_tags()> sized{ from_tag };
        CHECK(sized.get_view().contains(tag));

        constexpr TagSet empty
            = get_tag_set<false>([]() { return "a format string"; });
        static_assert(empty.n_tags() == 0);

        static_assert(
            get_fmt_str<false>([] { return "first"; }, [] { return "second"; })
            == "first");
        static_assert(
            get_fmt_str<true>([] { return "first"; }, [] { return "second"; })
            == "second");
    }

    TEST_CASE("queue capacity is clamped to fit at least one control event")
    {
        const papper::diagnostics::DiagnosticHandler previous
            = papper::detail::diagnostics::diagnostic_handler.load();
        papper::detail::diagnostics::diagnostic_handler.store(capture_handler);
        warnings.clear();

        CHECK(clamp_queue_capacity(1 << 20) == (1 << 20));
        CHECK(clamp_queue_capacity(control_event_encoded_size)
              == control_event_encoded_size);
        CHECK(warnings.empty());

        CHECK(clamp_queue_capacity(0) == control_event_encoded_size);
        CHECK(clamp_queue_capacity(control_event_encoded_size - 1)
              == control_event_encoded_size);
        CHECK(warnings.size() == 2);

        papper::detail::diagnostics::diagnostic_handler.store(previous);
    }

    TEST_CASE("control event encoded size")
    {
        static_assert(control_event_encoded_size
                      == sizeof(EventHeader) + sizeof(ControlEventType)
                             + sizeof(ControlEvent) + sizeof(void*));
    }

    TEST_CASE("control event type names")
    {
        CHECK(std::string_view{
                  control_event_type_to_string(ControlEventType::SetSinks) }
              == "SetSinks");
        CHECK(std::string_view{
                  control_event_type_to_string(ControlEventType::Callback) }
              == "Callback");
        CHECK(std::string_view{ control_event_type_to_string(
                  ControlEventType::SleepDuration) }
              == "SleepDuration");
    }

    TEST_CASE("ThreadContext")
    {
        ThreadContext a{ 1000 };
        ThreadContext b{ 4096 };

        SUBCASE("queue capacity")
        {
            CHECK(a.get_queue().get_capacity() == 1024);
            CHECK(b.get_queue().get_capacity() == 4096);
        }

        SUBCASE("unique ids and default names")
        {
            CHECK(a.get_id() != b.get_id());
            CHECK(a.get_name() == "thread_" + std::to_string(a.get_id()));
            CHECK(b.get_name() == "thread_" + std::to_string(b.get_id()));
        }

        SUBCASE("set_name")
        {
            a.set_name("renamed");
            CHECK(a.get_name() == "renamed");
            CHECK(b.get_name() != "renamed");
        }

        SUBCASE("kill marks the thread as dead")
        {
            CHECK(a.thread_is_alive());
            a.kill();
            CHECK_FALSE(a.thread_is_alive());
            CHECK(b.thread_is_alive());
        }

        SUBCASE("copy buffer can hold the whole physical queue")
        {
            // The backend copies up to the physical capacity worth of events
            // into the copy buffer, so it must be at least that large. Writing
            // into the whole buffer must be valid
            QueueCopyBuffer& copy = a.get_queue_copy_buffer();
            const size_t physical = a.get_queue().get_physical_capacity();
            std::memset(copy.buffer, 0xFF, physical);
            CHECK(copy.bytes_contained == 0);
            CHECK(copy.read_pos == 0);
        }

        SUBCASE("control event status starts as not queued")
        {
            CHECK(a.get_ctrl_event_status()->load()
                  == ThreadControlEventStatus::NotQueued);
        }
    }

} // TEST_SUITE("Frontend")
