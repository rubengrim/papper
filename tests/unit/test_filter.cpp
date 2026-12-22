#include <doctest/doctest.h>

#include "papper/filter.h"
#include "papper/log_event.h"

using namespace papper;

namespace
{

constexpr Tag net{ "net" };
constexpr Tag db{ "db" };
constexpr Tag ui{ "ui" };

constexpr TagSet no_tags{};
constexpr TagSet net_tags{ net };
constexpr TagSet db_tags{ db };
constexpr TagSet net_db_tags = net | db;
constexpr TagSet all_tags = net | db | ui;

constexpr LogEventData make_event(LogLevel level, const TagSet& tags)
{
    return LogEventData{
        .level = level,
        .tags = tags,
        .thread_name = "thread",
        .timestamp = {},
        .filename = "file.cpp",
        .function_name = "fn",
        .linenumber = 1,
        .message = "message",
    };
}

} // namespace

TEST_SUITE("Filter")
{

TEST_CASE("accept_all and reject_all")
{
    const auto event = make_event(LogLevel::Info, net_tags);
    CHECK(filter::accept_all().evaluate(event));
    CHECK_FALSE(filter::reject_all().evaluate(event));
}

TEST_CASE("any_of")
{
    const auto f = filter::any_of(net, ui);
    CHECK(f.evaluate(make_event(LogLevel::Info, net_tags)));
    CHECK(f.evaluate(make_event(LogLevel::Info, net_db_tags)));
    CHECK(f.evaluate(make_event(LogLevel::Info, all_tags)));
    CHECK_FALSE(f.evaluate(make_event(LogLevel::Info, db_tags)));
    CHECK_FALSE(f.evaluate(make_event(LogLevel::Info, no_tags)));

    // With no tags nothing matches
    CHECK_FALSE(filter::any_of().evaluate(make_event(LogLevel::Info, all_tags)));
}

TEST_CASE("all_of")
{
    const auto f = filter::all_of(net, db);
    CHECK(f.evaluate(make_event(LogLevel::Info, net_db_tags)));
    CHECK(f.evaluate(make_event(LogLevel::Info, all_tags)));
    CHECK_FALSE(f.evaluate(make_event(LogLevel::Info, net_tags)));
    CHECK_FALSE(f.evaluate(make_event(LogLevel::Info, no_tags)));

    // Vacuously true with no tags
    CHECK(filter::all_of().evaluate(make_event(LogLevel::Info, no_tags)));
}

TEST_CASE("none_of")
{
    const auto f = filter::none_of(net, ui);
    CHECK(f.evaluate(make_event(LogLevel::Info, no_tags)));
    CHECK(f.evaluate(make_event(LogLevel::Info, db_tags)));
    CHECK_FALSE(f.evaluate(make_event(LogLevel::Info, net_tags)));
    CHECK_FALSE(f.evaluate(make_event(LogLevel::Info, all_tags)));

    CHECK(filter::none_of().evaluate(make_event(LogLevel::Info, all_tags)));
}

TEST_CASE("level predicates")
{
    const LogLevel levels[] = { LogLevel::Trace, LogLevel::Debug,
                                LogLevel::Info,  LogLevel::Warn,
                                LogLevel::Error, LogLevel::Fatal };

    for (LogLevel level : levels)
    {
        CAPTURE(level);
        const auto event = make_event(level, no_tags);
        CHECK(filter::level_min(LogLevel::Warn).evaluate(event)
              == (level >= LogLevel::Warn));
        CHECK(filter::level_max(LogLevel::Debug).evaluate(event)
              == (level <= LogLevel::Debug));
        CHECK(filter::level_equal(LogLevel::Info).evaluate(event)
              == (level == LogLevel::Info));
    }
}

TEST_CASE("logical operators")
{
    const auto info_net = make_event(LogLevel::Info, net_tags);
    const auto error_net = make_event(LogLevel::Error, net_tags);
    const auto error_db = make_event(LogLevel::Error, db_tags);
    const auto trace_none = make_event(LogLevel::Trace, no_tags);

    SUBCASE("and")
    {
        const auto f
            = filter::any_of(net) && filter::level_min(LogLevel::Error);
        CHECK(f.evaluate(error_net));
        CHECK_FALSE(f.evaluate(info_net));
        CHECK_FALSE(f.evaluate(error_db));
    }

    SUBCASE("or")
    {
        const auto f
            = filter::any_of(db) || filter::level_equal(LogLevel::Trace);
        CHECK(f.evaluate(error_db));
        CHECK(f.evaluate(trace_none));
        CHECK_FALSE(f.evaluate(info_net));
    }

    SUBCASE("not")
    {
        const auto f = !filter::any_of(net);
        CHECK(f.evaluate(error_db));
        CHECK(f.evaluate(trace_none));
        CHECK_FALSE(f.evaluate(info_net));

        CHECK((!filter::reject_all()).evaluate(info_net));
        CHECK((!!filter::accept_all()).evaluate(info_net));
    }

    SUBCASE("nested expression")
    {
        // (net and at least warn) or (db and not fatal)
        const auto f = (filter::any_of(net)
                        && filter::level_min(LogLevel::Warn))
                       || (filter::any_of(db)
                           && !filter::level_equal(LogLevel::Fatal));

        CHECK(f.evaluate(error_net));
        CHECK(f.evaluate(error_db));
        CHECK_FALSE(f.evaluate(info_net));
        CHECK_FALSE(f.evaluate(make_event(LogLevel::Fatal, db_tags)));
        CHECK_FALSE(f.evaluate(trace_none));
    }
}

TEST_CASE("filter expressions can be evaluated at compile time")
{
    constexpr auto f = filter::all_of(net, db)
                       && !filter::level_max(LogLevel::Debug);
    static_assert(f.evaluate(make_event(LogLevel::Warn, all_tags)));
    static_assert(!f.evaluate(make_event(LogLevel::Debug, all_tags)));
    static_assert(!f.evaluate(make_event(LogLevel::Warn, net_tags)));
}

TEST_CASE("FilterExpression concept")
{
    static_assert(detail::FilterExpression<decltype(filter::accept_all())>);
    static_assert(detail::FilterExpression<decltype(filter::any_of(net))>);
    static_assert(detail::FilterExpression<decltype(filter::any_of(net)
                                                    && filter::reject_all())>);
    static_assert(!detail::FilterExpression<int>);
    static_assert(!detail::FilterExpression<detail::FilterFn>);
}

} // TEST_SUITE("Filter")
