#pragma once

#include <atomic>

#ifndef PAPPER_MAX_TAGS_PER_EVENT
#define PAPPER_MAX_TAGS_PER_EVENT 16
#endif

#ifndef PAPPER_MAX_PATTERN_FIELDS
#define PAPPER_MAX_PATTERN_FIELDS 32
#endif

// The length after the pattern has been expanded into a format string, where
// for example a color field takes up as much space as its color codes
#ifndef PAPPER_MAX_PATTERN_LENGTH
#define PAPPER_MAX_PATTERN_LENGTH 1024
#endif

#define PAPPER_DEFAULT_FORMATTER_PATTERN                                      \
    "{color:level}[{date:Ymd-} {time:HMSus}] {level:padded} "                 \
    "{file}:{line}{tags: [*]} {message}{namedfields: \\{*\\}}{color:reset}"

namespace papper::detail::globals
{

static inline constexpr size_t alignment = 128;
inline std::atomic<size_t> default_queue_size = 1048576; // 1Mb

}
