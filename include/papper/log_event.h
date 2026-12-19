#pragma once

#include <string_view>

#include "papper/level.h"
#include "papper/tag.h"

namespace papper
{

struct LogEventData
{
    LogLevel level;
    // TODO: Make into unique_ptr
    const TagBundle* tags;
    std::string_view thread_name;
    std::chrono::sys_time<std::chrono::nanoseconds> timestamp;
    std::string_view filename;
    std::string_view function_name;
    uint32_t linenumber;
    std::string_view message;
};

}
