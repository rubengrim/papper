#pragma once

#include <chrono>

namespace papper
{

// A time point in UTC together with the UTC offset so it can be converted to
// local time
struct TimePoint
{
    std::chrono::sys_time<std::chrono::nanoseconds> utc_time;
    std::chrono::nanoseconds utc_offset;

    std::chrono::sys_time<std::chrono::nanoseconds> in_local_time() const
    {
        return utc_time + utc_offset;
    }
};

}
