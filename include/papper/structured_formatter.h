#pragma once

#include <string>

#include "papper/detail/formatter.h"
#include "papper/detail/time_format.h"
#include "papper/time_point.h"

namespace papper
{

struct StructuredFormatterConfig
{
    std::string timestamp = "timestamp"; // ISO 8601 in UTC
    std::string level = "level";
    std::string file = "file";
    std::string line = "line";
    std::string function = "";
    std::string thread = "thread";
    std::string tags = "tags";
    std::string message = "message";
    std::string fields = "fields";
};

class StructuredFormatter : public detail::Formatter
{
  public:
    // StructuredFormatter does not support color output
    // A request to format with color just calls the non-color variant
    virtual void format_colored(const LogEventData& data, std::string& out,
                                const ColorConfig&) const final
    {
        format(data, out);
    }

  protected:
    // TODO: Add nanosecond version
    // Appends the time in UTC: 2026-12-22T13:03:11.123456Z
    static void append_timestamp(std::string& out, const TimePoint& timepoint)
    {
        detail::append_iso8601_utc<detail::SubsecondPrecision::Micros>(
            out, timepoint);
    }
};

}
