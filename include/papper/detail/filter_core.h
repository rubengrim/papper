#pragma once

#include <concepts>
#include <functional>

#include "papper/level.h"
#include "papper/log_event.h"
#include "papper/tag.h"

namespace papper
{

using FilterFn = std::function<bool(const LogEventData&)>;

}

namespace papper::detail
{

struct FilterExpressionBase
{
};

template <typename T>
concept FilterExpression
    = std::derived_from<std::remove_cvref_t<T>, FilterExpressionBase>;

/* Operators */

template <FilterExpression L, FilterExpression R>
class OperatorAnd : public FilterExpressionBase
{
  public:
    constexpr OperatorAnd(const L& left, const R& right)
        : _left{ left }, _right{ right }
    {
    }

    constexpr bool evaluate(const LogEventData& event) const
    {
        return _left.evaluate(event) && _right.evaluate(event);
    }

  private:
    L _left;
    R _right;
};

template <FilterExpression L, FilterExpression R>
class OperatorOr : public FilterExpressionBase
{
  public:
    constexpr OperatorOr(const L& left, const R& right)
        : _left{ left }, _right{ right }
    {
    }

    constexpr bool evaluate(const LogEventData& event) const
    {
        return _left.evaluate(event) || _right.evaluate(event);
    }

  private:
    L _left;
    R _right;
};

template <FilterExpression E>
class OperatorNot : public FilterExpressionBase
{
  public:
    constexpr OperatorNot(const E& expr) : _expr{ expr } {}

    constexpr bool evaluate(const LogEventData& event) const
    {
        return !_expr.evaluate(event);
    }

  private:
    E _expr;
};

template <FilterExpression L, FilterExpression R>
constexpr auto operator&&(const L& lhs, const R& rhs)
{
    return OperatorAnd<L, R>{ lhs, rhs };
}

template <FilterExpression L, FilterExpression R>
constexpr auto operator||(const L& lhs, const R& rhs)
{
    return OperatorOr<L, R>{ lhs, rhs };
}

template <FilterExpression E>
constexpr auto operator!(const E& expr)
{
    return OperatorNot<E>{ expr };
}

/* Tag predicates */

class TagPredicate : public FilterExpressionBase
{
  public:
    template <typename... Ts>
        requires((std::is_same_v<Ts, Tag>) && ...)
    constexpr TagPredicate(const Ts&... tags)
    {
        ((_tag_ids[_n_tags++] = tags.id()), ...);
    }

  protected:
    TagId _tag_ids[PAPPER_MAX_TAGS_PER_EVENT] = {};
    size_t _n_tags = 0;
};

class TagPredicateAnyOf : public TagPredicate
{
  public:
    using TagPredicate::TagPredicate;

    constexpr bool evaluate(const LogEventData& event) const
    {
        for (size_t i = 0; i < _n_tags; i++)
        {
            if (event.tags.contains(_tag_ids[i]))
            {
                return true;
            }
        }

        return false;
    }
};

class TagPredicateAllOf : public TagPredicate
{
  public:
    using TagPredicate::TagPredicate;

    constexpr bool evaluate(const LogEventData& event) const
    {
        for (size_t i = 0; i < _n_tags; i++)
        {
            if (!event.tags.contains(_tag_ids[i]))
            {
                return false;
            }
        }

        return true;
    }
};

class TagPredicateNoneOf : public TagPredicate
{
  public:
    using TagPredicate::TagPredicate;

    constexpr bool evaluate(const LogEventData& event) const
    {
        for (size_t i = 0; i < _n_tags; i++)
        {
            if (event.tags.contains(_tag_ids[i]))
            {
                return false;
            }
        }

        return true;
    }
};

/* Level predicates */

class LevelPredicate : public FilterExpressionBase
{
  public:
    constexpr LevelPredicate(const LogLevel level) : _level{ level } {}

  protected:
    LogLevel _level;
};

class LevelPredicateMin : public LevelPredicate
{
  public:
    using LevelPredicate::LevelPredicate;

    constexpr bool evaluate(const LogEventData& event) const
    {
        return event.level >= _level;
    }
};

class LevelPredicateMax : public LevelPredicate
{
  public:
    using LevelPredicate::LevelPredicate;

    constexpr bool evaluate(const LogEventData& event) const
    {
        return event.level <= _level;
    }
};

class LevelPredicateEqual : public LevelPredicate
{
  public:
    using LevelPredicate::LevelPredicate;

    constexpr bool evaluate(const LogEventData& event) const
    {
        return event.level == _level;
    }
};

/* Accept all and Reject all */

// Passes all events
class AcceptAll : public FilterExpressionBase
{
  public:
    constexpr bool evaluate(const LogEventData&) const
    {
        return true;
    }
};

// Passes no events
class RejectAll : public FilterExpressionBase
{
  public:
    constexpr bool evaluate(const LogEventData&) const
    {
        return false;
    }
};

}
