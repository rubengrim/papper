#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "papper/detail/field.h"
#include "papper/level.h"
#include "papper/tag.h"
#include "papper/time_point.h"

namespace papper
{

// Contains data associated with a single log event
//
// Is only guaranteed to be valid until the backend starts processing the next
// event
struct LogEventData
{
    LogLevel level;
    const TagSet& tags;
    std::string_view thread_name;
    TimePoint timepoint;
    std::string_view filename;
    std::string_view function_name;
    uint32_t linenumber;
    std::span<const NamedField> named_fields = {};
    std::string_view message;
};

}
