#include <doctest/doctest.h>

#include <chrono>
#include <string>

#include "papper/detail/time_format.h"
#include "papper/time_point.h"

using namespace std::chrono;
using papper::TimePoint;
using papper::detail::append_iso8601_local;
using papper::detail::append_iso8601_utc;
using papper::detail::SubsecondPrecision;

namespace
{

// 2026-12-22 13:03:11.123456789 UTC
constexpr sys_time<nanoseconds> base_time
    = sys_days{ year{ 2026 } / December / 22 } + hours{ 13 } + minutes{ 3 }
      + seconds{ 11 } + nanoseconds{ 123456789 };

template <SubsecondPrecision Precision = SubsecondPrecision::Micros>
std::string utc(sys_time<nanoseconds> time, minutes offset = minutes{ 0 })
{
    std::string out;
    append_iso8601_utc<Precision>(out,
                                  { .utc_time = time, .utc_offset = offset });
    return out;
}

template <SubsecondPrecision Precision = SubsecondPrecision::Micros>
std::string local(sys_time<nanoseconds> time, minutes offset = minutes{ 0 })
{
    std::string out;
    append_iso8601_local<Precision>(
        out, { .utc_time = time, .utc_offset = offset });
    return out;
}

} // namespace

TEST_SUITE("Time format")
{

    TEST_CASE("timestamps are appended to existing content")
    {
        const TimePoint timepoint{ .utc_time = base_time,
                                   .utc_offset = hours{ 1 } };
        std::string out = "time: ";
        append_iso8601_utc<SubsecondPrecision::Micros>(out, timepoint);
        out += ' ';
        append_iso8601_local<SubsecondPrecision::Micros>(out, timepoint);
        CHECK(out
              == "time: 2026-12-22T13:03:11.123456Z "
                 "2026-12-22T14:03:11.123456+01:00");
    }

    TEST_CASE("every precision")
    {
        CHECK(utc<SubsecondPrecision::Seconds>(base_time)
              == "2026-12-22T13:03:11Z");
        CHECK(utc<SubsecondPrecision::Micros>(base_time)
              == "2026-12-22T13:03:11.123456Z");
        CHECK(utc<SubsecondPrecision::Nanos>(base_time)
              == "2026-12-22T13:03:11.123456789Z");
        CHECK(local<SubsecondPrecision::Seconds>(base_time)
              == "2026-12-22T13:03:11+00:00");
        CHECK(local<SubsecondPrecision::Nanos>(base_time)
              == "2026-12-22T13:03:11.123456789+00:00");
    }

    TEST_CASE("every part is zero padded")
    {
        const auto time = sys_days{ year{ 2026 } / January / 2 } + hours{ 3 }
                          + minutes{ 4 } + seconds{ 5 } + nanoseconds{ 6007 };
        CHECK(utc(time) == "2026-01-02T03:04:05.000006Z");
        CHECK(utc<SubsecondPrecision::Nanos>(time)
              == "2026-01-02T03:04:05.000006007Z");
        CHECK(utc(sys_days{ year{ 2026 } / January / 2 })
              == "2026-01-02T00:00:00.000000Z");
    }

    TEST_CASE("UTC offsets")
    {
        CHECK(local(base_time, minutes{ 0 })
              == "2026-12-22T13:03:11.123456+00:00");
        CHECK(local(base_time, minutes{ 5 * 60 + 45 })
              == "2026-12-22T18:48:11.123456+05:45");
        CHECK(local(base_time, -minutes{ 3 * 60 + 30 })
              == "2026-12-22T09:33:11.123456-03:30");
        CHECK(local(base_time, -minutes{ 30 })
              == "2026-12-22T12:33:11.123456-00:30");

        // The offset never affects UTC output
        CHECK(utc(base_time, hours{ 9 }) == utc(base_time));
    }

    TEST_CASE("day and year rollover")
    {
        const auto last_ns_of_year
            = sys_days{ year{ 2027 } / January / 1 } - nanoseconds{ 1 };
        CHECK(utc(last_ns_of_year) == "2026-12-31T23:59:59.999999Z");
        CHECK(utc(last_ns_of_year + nanoseconds{ 1 })
              == "2027-01-01T00:00:00.000000Z");

        // The local year differs from the UTC year
        CHECK(local(last_ns_of_year, hours{ 1 })
              == "2027-01-01T00:59:59.999999+01:00");
        CHECK(local(last_ns_of_year + nanoseconds{ 1 }, -hours{ 1 })
              == "2026-12-31T23:00:00.000000-01:00");
    }

    TEST_CASE("alternating between UTC and local time")
    {
        for (int i = 0; i < 3; i++)
        {
            CAPTURE(i);
            const auto time = base_time + seconds{ i };
            const std::string s = std::to_string(11 + i);
            CHECK(utc(time, hours{ 12 })
                  == "2026-12-22T13:03:" + s + ".123456Z");
            CHECK(local(time, hours{ 12 })
                  == "2026-12-23T01:03:" + s + ".123456+12:00");
        }
    }

    TEST_CASE("time going backwards")
    {
        CHECK(utc(base_time + days{ 1 }) == "2026-12-23T13:03:11.123456Z");
        CHECK(utc(base_time) == "2026-12-22T13:03:11.123456Z");
        CHECK(utc(base_time - seconds{ 1 }) == "2026-12-22T13:03:10.123456Z");
    }

    TEST_CASE("times before the epoch")
    {
        CHECK(utc<SubsecondPrecision::Nanos>(
                  sys_time<nanoseconds>{ nanoseconds{ -1 } })
              == "1969-12-31T23:59:59.999999999Z");
    }

} // TEST_SUITE("Time format")
