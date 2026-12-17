#include <cstdlib>
#include <fcntl.h>
#include <string_view>
#include <type_traits>
#include <unistd.h>

#include "papper/detail/core.h"
#include "papper/detail/level.h"
#include "papper/detail/tag.h"
#include "papper/papper.h"

#define PAPPER_GET_FIRST(first, ...) first

#define PAPPER_REMOVE_FIRST(first, ...) __VA_ARGS__

// If the call has tags, the second argument is the format string, otherwise
// the first argument is the format string
template <bool HasTags, typename FirstArgF, typename SecondArgF>
consteval std::string_view get_fmt_str(FirstArgF arg1, SecondArgF arg2)
{
    if constexpr (HasTags)
    {
        return arg2();
    }
    else
    {
        return arg1();
    }
}

// If the call has tags, the first argument is the format string, so it should
// not be pushed as a format arg
template <bool HasTags, bool Blocking, typename First, typename... Rest>
void resolve_args_and_push(
    const papper::detail::CallSiteStaticData& static_data, First&& first,
    Rest&&... rest)
{
    if constexpr (HasTags)
    {
        papper::detail::push_log_event<Blocking>(&static_data, rest...);
    }
    else
    {
        papper::detail::push_log_event<Blocking>(&static_data, first, rest...);
    }
}

// Specialization for log calls with no tags and no format args, only a format
// string
template <bool HasTags, bool Blocking>
void resolve_args_and_push(
    const papper::detail::CallSiteStaticData& static_data)
{
    papper::detail::push_log_event<Blocking>(&static_data);
}

// This is only declared, and never called
//
// It is used together with decltype to get the correct DecodingFunction, which
// holds the actual function pointer
template <bool HasTags, typename CompileFmtStr, typename First,
          typename... Rest>
auto get_decoding_fn(CompileFmtStr, First&&, Rest&&...) -> std::conditional_t<
    HasTags,
    papper::detail::DecodingFunction<CompileFmtStr,
                                     std::remove_cvref_t<Rest>...>,
    papper::detail::DecodingFunction<CompileFmtStr, std::remove_cvref_t<First>,
                                     std::remove_cvref_t<Rest>...>>;

// Specialization for log calls with no tags and no format args, only a format
// string
template <bool HasTags, typename CompileFmtStr>
auto get_decoding_fn(CompileFmtStr)
    -> papper::detail::DecodingFunction<CompileFmtStr>;

template <typename T>
constexpr bool is_tags(T)
{
    return std::is_same_v<T, papper::detail::TagIds>;
}

// clang-format off
#define PAPPER_COMPILE_STRING(str)                                            \
    [] {                                                                      \
        struct PapperCompileString : fmt::compiled_string                     \
        {                                                                     \
            using char_type = char;                                           \
            constexpr explicit operator fmt::string_view() const              \
            {                                                                 \
                return str;                                                   \
            }                                                                 \
        };                                                                    \
        return PapperCompileString{};                                         \
    }()

#define PAPPER_TRACE_T(arg1, ...)                                             \
{                                                                             \
    static constexpr bool arg1_is_tags = is_tags(arg1);                           \
    static constexpr std::string_view fmt_str                                 \
        = get_fmt_str<arg1_is_tags>(                                              \
                [&] { return arg1; },                                                         \
                [&] { return PAPPER_GET_FIRST(__VA_ARGS__ __VA_OPT__(,) ""); });              \
    static constexpr auto compile_fmt_str = PAPPER_COMPILE_STRING(fmt_str);   \
    static constexpr papper::detail::CallSiteStaticData static_data = {       \
        papper::LogLevel::Trace,                                              \
        decltype(get_decoding_fn<arg1_is_tags>(                                   \
                    compile_fmt_str __VA_OPT__(,) __VA_ARGS__))::value,       \
        std::source_location::current(),                                      \
    };                                                                        \
    resolve_args_and_push<arg1_is_tags, false>(static_data __VA_OPT__(,) __VA_ARGS__);             \
}
// clang-format on 

using namespace papper::detail;

int main()
{
    // static constexpr auto compiled_fmt_str = PAPPER_COMPILE_STRING(std::string_view{"hej"});       
    std::string a = "hej";

    PAPPER_TRACE_T("$user $renderer"_t, "message {}", 1);
    PAPPER_TRACE_T("message {}", 1);

    // PAPPER_TRACE("fmt_str: {}", fmt_str);
    // for (size_t i = 0; i < ids.count; i++)
    // {
    //     PAPPER_TRACE("found tag: {}", ids.ids[i]);
    // }
}
