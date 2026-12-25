#pragma once

#include <atomic>

#ifndef PAPPER_MAX_NUM_SINKS
#define PAPPER_MAX_NUM_SINKS 64
#endif

#ifndef PAPPER_TAG_MARKER
#define PAPPER_TAG_MARKER '#'
#endif

#ifndef PAPPER_MAX_TAGS_PER_EVENT
#define PAPPER_MAX_TAGS_PER_EVENT 16
#endif

#ifndef PAPPER_MAX_TAG_SET_DISPLAY_SIZE
#define PAPPER_MAX_TAG_SET_DISPLAY_SIZE 256
#endif

#define PAPPER_DEFAULT_FORMATTER_PATTERN                                      \
    "{color:level}[{date:Ymd-} {time:HMSus}] {level:padded} "                 \
    "{file}:{line}{tags: [*]} {message}{namedfields: \\{*\\}}{color:reset}"

namespace papper::detail::globals
{

static inline constexpr size_t alignment = 128;
static inline std::atomic<size_t> default_queue_size = 1048576; // 1Mb

}
