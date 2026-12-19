#pragma once

#include <atomic>

namespace papper::detail::globals
{

static inline constexpr size_t alignment = 128;
static inline std::atomic<size_t> default_queue_size = 1048576; // 1Mb

}
