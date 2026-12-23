#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include <fmt/chrono.h>
#include <fmt/format.h>

#include "fmt/compile.h"
#include "papper/time_point.h"

/* These are not thread safe and are only meant to be used from the backend
 * thread */

namespace papper::detail
{

enum class TimeZone
{
    Utc,
    Local,
};

enum class DateLayout
{
    YMD,      // 2026-11-22
    MDY,      // 11-22-2026
    YMDSlash, // 2026/11/22
    MDYSlash, // 11/22/2026
};

template <TimeZone Zone>
std::chrono::sys_time<std::chrono::nanoseconds>
in_zone(const TimePoint& timepoint)
{
    if constexpr (Zone == TimeZone::Utc)
    {
        return timepoint.utc_time;
    }
    else
    {
        return timepoint.in_local_time();
    }
}

// Formats a time point according to a format string, and caches it so that it
// only needs to reformat when the time has changed by at least Resolution
//
// For instance, H:M:S only changes once every second, so
// TimeTextCache<std::chrono::seconds> would reformat only when the seconds
// part of the time point differs from the cached value
template <typename Resolution, size_t Size>
struct TimeTextCache
{
    std::chrono::sys_time<Resolution> last_update
        = std::chrono::sys_time<Resolution>::min();
    char text[Size] = {};

    template <typename CompiledFmtStr>
    std::string_view get(std::chrono::sys_time<std::chrono::nanoseconds> time,
                         const CompiledFmtStr& format)
    {
        auto rounded = std::chrono::floor<Resolution>(time);
        if (rounded != last_update)
        {
            fmt::format_to_n(text, Size, format, rounded);
            last_update = rounded;
        }

        return { text, Size };
    }
};

// Returns the date part of the time point as text, formatted according to
// Layout
//
// The returned view is valid until the next call with the
// same template arguments
template <TimeZone Zone, DateLayout Layout>
std::string_view get_date_text(const TimePoint& timepoint)
{
    static constinit TimeTextCache<std::chrono::days, 10> cache;

    const auto time = in_zone<Zone>(timepoint);
    if constexpr (Layout == DateLayout::YMD)
    {
        return cache.get(time, FMT_COMPILE("{:%Y-%m-%d}"));
    }
    else if constexpr (Layout == DateLayout::MDY)
    {
        return cache.get(time, FMT_COMPILE("{:%m-%d-%Y}"));
    }
    else if constexpr (Layout == DateLayout::YMDSlash)
    {
        return cache.get(time, FMT_COMPILE("{:%Y/%m/%d}"));
    }
    else
    {
        static_assert(Layout == DateLayout::MDYSlash);
        return cache.get(time, FMT_COMPILE("{:%m/%d/%Y}"));
    }
}

// Returns the HMS part of the time point as text, formatted according to
// Layout
//
// The returned view is valid until the next call with the
// same template arguments
template <TimeZone Zone>
std::string_view get_hms_text(const TimePoint& timepoint)
{
    static constinit TimeTextCache<std::chrono::seconds, 8> cache;
    return cache.get(in_zone<Zone>(timepoint), FMT_COMPILE("{:%H:%M:%S}"));
}

template <typename Duration>
int64_t
get_subsecond_part(std::chrono::sys_time<std::chrono::nanoseconds> time)
{
    return std::chrono::floor<Duration>(
               time - std::chrono::floor<std::chrono::seconds>(time))
        .count();
}

enum class SubsecondPrecision
{
    Seconds, // 17:23:11
    Micros,  // 17:23:11.123456
    Nanos,   // 17:23:11.123456789
};

// Appends the date and time without any time zone information
template <TimeZone Zone, SubsecondPrecision Precision>
void append_iso8601_date_time(std::string& out, const TimePoint& timepoint)
{
    out.append(get_date_text<Zone, DateLayout::YMD>(timepoint));
    out.push_back('T');
    out.append(get_hms_text<Zone>(timepoint));

    const auto time = in_zone<Zone>(timepoint);
    if constexpr (Precision == SubsecondPrecision::Micros)
    {

        fmt::format_to(std::back_inserter(out),
                       FMT_COMPILE(".{:06}"),
                       get_subsecond_part<std::chrono::microseconds>(time));
    }
    else if constexpr (Precision == SubsecondPrecision::Nanos)
    {
        fmt::format_to(std::back_inserter(out),
                       FMT_COMPILE(".{:09}"),
                       get_subsecond_part<std::chrono::nanoseconds>(time));
    }
}

// Appends the time in UTC: 2026-12-22T13:03:11.123456Z
template <SubsecondPrecision Precision>
inline void append_iso8601_utc(std::string& out, const TimePoint& timepoint)
{
    append_iso8601_date_time<TimeZone::Utc, Precision>(out, timepoint);
    out.push_back('Z');
}

// Appends the local time and its UTC offset: 2026-12-22T14:03:11.123456+01:00
template <SubsecondPrecision Precision>
inline void append_iso8601_local(std::string& out, const TimePoint& timepoint)
{
    append_iso8601_date_time<TimeZone::Local, Precision>(out, timepoint);

    const int32_t offset_minutes
        = std::chrono::duration_cast<std::chrono::minutes>(
              timepoint.utc_offset)
              .count();
    const int32_t abs_minutes
        = offset_minutes < 0 ? -offset_minutes : offset_minutes;
    fmt::format_to(std::back_inserter(out),
                   FMT_COMPILE("{}{:02}:{:02}"),
                   offset_minutes < 0 ? '-' : '+',
                   abs_minutes / 60,
                   abs_minutes % 60);
}

}
