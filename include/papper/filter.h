#pragma once

#include <type_traits>

#include "papper/detail/filter_core.h"
#include "papper/tag.h"

namespace papper::filter
{

constexpr detail::AcceptAll accept_all()
{
    return detail::AcceptAll{};
}

constexpr detail::RejectAll reject_all()
{
    return detail::RejectAll{};
}

template <typename... Ts>
requires((std::is_same_v<Ts, Tag>) && ...) constexpr detail::TagPredicateAnyOf
    any_of(const Ts&... tags)
{
    return detail::TagPredicateAnyOf{ tags... };
}

template <typename... Ts>
requires((std::is_same_v<Ts, Tag>) && ...) constexpr detail::TagPredicateAllOf
    all_of(const Ts&... tags)
{
    return detail::TagPredicateAllOf{ tags... };
}

template <typename... Ts>
requires((std::is_same_v<Ts, Tag>) && ...) constexpr detail::TagPredicateNoneOf
    none_of(const Ts&... tags)
{
    return detail::TagPredicateNoneOf{ tags... };
}

constexpr detail::LevelPredicateMin level_min(const LogLevel level)
{
    return detail::LevelPredicateMin{ level };
}

constexpr detail::LevelPredicateMax level_max(const LogLevel level)
{
    return detail::LevelPredicateMax{ level };
}

constexpr detail::LevelPredicateEqual level_equal(const LogLevel level)
{
    return detail::LevelPredicateEqual{ level };
}

}
