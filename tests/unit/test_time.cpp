#include <doctest/doctest.h>

#include <chrono>
#include <ctime>
#include <iostream>
#include <thread>

#include "papper/detail/time.h"
#include "papper/time_point.h"

using papper::detail::Clock;
using papper::detail::read_tsc;
using papper::TimePoint;

namespace
{

// Current offset of the local time zone from UTC
std::chrono::seconds local_utc_offset()
{
    const std::time_t t = std::time(nullptr);
    std::tm local{};
    localtime_r(&t, &local);
    return std::chrono::seconds{ local.tm_gmtoff };
}

} // namespace

TEST_SUITE("Time")
{

    TEST_CASE("the tsc is monotonic")
    {
        uint64_t previous = read_tsc();
        for (int i = 0; i < 10000; i++)
        {
            const uint64_t now = read_tsc();
            REQUIRE(now >= previous);
            previous = now;
        }
    }

    TEST_CASE("Clock initializes on supported CPUs")
    {
        Clock clock;
        CHECK(clock.init());
    }

    TEST_CASE("Clock converts tsc ticks to nanoseconds")
    {
        Clock clock;
        REQUIRE(clock.init());

        CHECK(clock.to_ns(0) == 0.0);

        using namespace std::chrono;
        const auto wall_start = steady_clock::now();
        const uint64_t tsc_start = read_tsc();
        std::this_thread::sleep_for(milliseconds(50));
        const uint64_t tsc_end = read_tsc();
        const auto wall_end = steady_clock::now();

        const double measured_ns = clock.to_ns(tsc_end - tsc_start);
        const double wall_ns
            = (double)duration_cast<nanoseconds>(wall_end - wall_start)
                  .count();

        // The tsc and steady clock should agree within a few percent
        CHECK(measured_ns >= 45e6);
        CHECK(measured_ns == doctest::Approx(wall_ns).epsilon(0.05));
    }

    TEST_CASE("Clock converts tsc timestamps to UTC wall clock time")
    {
        Clock clock;
        REQUIRE(clock.init());

        using namespace std::chrono;
        const auto expected
            = time_point_cast<nanoseconds>(system_clock::now());
        const auto converted = clock.raw_timestamp_to_wall_time(read_tsc());

        const auto diff = converted.utc_time - expected;
        CHECK(abs(duration_cast<milliseconds>(diff).count()) < 50);
        CHECK(converted.utc_offset == local_utc_offset());
    }

    TEST_CASE("TimePoint applies the UTC offset only for local time")
    {
        using namespace std::chrono;
        const sys_time<nanoseconds> utc
            = sys_days{ year{ 2026 } / December / 22 } + hours{ 23 };

        for (const minutes offset :
             { minutes{ 0 }, minutes{ 120 }, minutes{ -210 } })
        {
            CAPTURE(offset.count());
            const TimePoint timepoint{ .utc_time = utc, .utc_offset = offset };
            CHECK(timepoint.utc_time == utc);
            CHECK(timepoint.in_local_time() == utc + offset);
        }
    }

    TEST_CASE("Clock conversion is monotonic and tracks elapsed time")
    {
        Clock clock;
        REQUIRE(clock.init());

        using namespace std::chrono;
        const uint64_t t1 = read_tsc();
        std::this_thread::sleep_for(milliseconds(20));
        const uint64_t t2 = read_tsc();

        const auto c1 = clock.raw_timestamp_to_wall_time(t1).utc_time;
        const auto c2 = clock.raw_timestamp_to_wall_time(t2).utc_time;
        CHECK(c2 > c1);
        CHECK(c2 - c1 >= milliseconds(19));
        CHECK(c2 - c1 < milliseconds(500));
    }

    TEST_CASE("timestamps from before the last sync are converted correctly")
    {
        Clock clock;
        REQUIRE(clock.init());

        using namespace std::chrono;
        const uint64_t before = read_tsc();
        std::this_thread::sleep_for(milliseconds(10));
        clock.sync_to_system_clock();
        const uint64_t after = read_tsc();

        const auto c_before
            = clock.raw_timestamp_to_wall_time(before).utc_time;
        const auto c_after = clock.raw_timestamp_to_wall_time(after).utc_time;
        CHECK(c_before < c_after);
        CHECK(c_after - c_before >= milliseconds(9));
    }

} // TEST_SUITE("Time")
