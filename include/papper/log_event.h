#pragma once

#include <chrono>
#include <string_view>

#include "papper/level.h"
#include "papper/tag.h"

namespace papper
{

struct LogEventData
{
    LogLevel level;
    const TagSet& tags;
    std::string_view thread_name;
    std::chrono::sys_time<std::chrono::nanoseconds> timestamp;
    std::string_view filename;
    std::string_view function_name;
    uint32_t linenumber;
    std::string_view message;
};

}
