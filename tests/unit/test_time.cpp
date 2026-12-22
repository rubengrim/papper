#include <doctest/doctest.h>

#include <chrono>
#include <ctime>
#include <iostream>
#include <thread>

#include "papper/detail/time.h"

using papper::detail::Clock;
using papper::detail::read_tsc;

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

    TEST_CASE("Clock converts tsc timestamps to local wall clock time")
    {
        Clock clock;
        REQUIRE(clock.init());

        using namespace std::chrono;
        const auto expected = time_point_cast<nanoseconds>(system_clock::now())
                              + local_utc_offset();
        const auto converted
            = clock.timestamp_to_local_system_time(read_tsc());

        const auto diff = converted - expected;
        CHECK(abs(duration_cast<milliseconds>(diff).count()) < 50);
    }

    TEST_CASE("Clock conversion is monotonic and tracks elapsed time")
    {
        Clock clock;
        REQUIRE(clock.init());

        using namespace std::chrono;
        const uint64_t t1 = read_tsc();
        std::this_thread::sleep_for(milliseconds(20));
        const uint64_t t2 = read_tsc();

        const auto c1 = clock.timestamp_to_local_system_time(t1);
        const auto c2 = clock.timestamp_to_local_system_time(t2);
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

        const auto c_before = clock.timestamp_to_local_system_time(before);
        const auto c_after = clock.timestamp_to_local_system_time(after);
        CHECK(c_before < c_after);
        CHECK(c_after - c_before >= milliseconds(9));
    }

} // TEST_SUITE("Time")
