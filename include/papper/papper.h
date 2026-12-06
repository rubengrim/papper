#pragma once

// IWYU pragma: always_keep

#include <memory>
#include <string_view>

#include "detail/core.h"
#include "detail/diagnostics.h"
#include "papper/detail/control_events.h"
#include "papper/detail/globals.h"
#include "papper/detail/pattern.h"
#include "papper/detail/sink_base.h"
#include "papper/detail/sink_store.h"

namespace papper
{

template <typename SinkT, typename... ConstructionArgs>
    requires std::derived_from<SinkT, detail::SinkBase>
SinkRef get_or_create_sink(std::string_view name, ConstructionArgs... args)
{
    return detail::SinkStore::get_or_create_instance()
        .get_or_create_sink<SinkT>(name, args...);
}

template <typename... Sinks>
    requires(std::is_same_v<Sinks, SinkRef> && ...)
inline void set_sinks(Sinks... sinks)
{
    bool found_null_sink = false;
    auto check_if_null = [&found_null_sink](SinkRef sink) {
        if (sink == nullptr)
        {
            found_null_sink = true;
        }
    };
    (check_if_null(sinks), ...);
    if (found_null_sink)
    {
        detail::diagnostics::report(
            DiagnosticLevel::Warning,
            "Called set_sinks() with at least one invalid sink (nullptr). "
            "Ignoring the call.");
        return;
    }

    const uint64_t mask = detail::pack_sinks_into_id_mask(sinks...);
    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sink_id_mask = mask };
    detail::push_control_event(detail::ControlEventType::SetSinks, event);
}

inline void register_sink(SinkRef sink)
{
    if (sink == nullptr)
    {
        detail::diagnostics::report(DiagnosticLevel::Warning,
                                    "Called register_sink() with an invalid "
                                    "sink (nullptr). Ignoring the call.");
        return;
    }

    const uint64_t mask = detail::pack_sinks_into_id_mask(sink);
    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sink_id_mask = mask };
    detail::push_control_event(detail::ControlEventType::RegisterSink, event);
}

inline void unregister_sink(SinkRef sink)
{
    if (sink == nullptr)
    {
        detail::diagnostics::report(DiagnosticLevel::Warning,
                                    "Called unregister_sink() with an invalid "
                                    "sink (nullptr). Ignoring the call.");
        return;
    }

    const uint64_t mask = detail::pack_sinks_into_id_mask(sink);
    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sink_id_mask = mask };
    detail::push_control_event(detail::ControlEventType::UnregisterSink,
                               event);
}

inline void set_min_level(const LogLevel level)
{
    detail::SinkStore::get_or_create_instance().set_min_level_for_all_sinks(
        level);
}

// Sets the pattern for all sinks
template <detail::StaticString PatternStr, size_t MaxFields = 16,
          size_t MaxFmtStrLen = 1000>
auto set_pattern()
{
    detail::SinkStore::get_or_create_instance().set_pattern_for_all_sinks(
        std::make_unique<
            detail::PatternFormatter<PatternStr, MaxFields, MaxFmtStrLen>>());
}

// Sets colors for all sinks
inline void set_colors(const ColorConfig& colors)
{
    detail::SinkStore::get_or_create_instance().set_colors_for_all_sinks(
        colors);
}

// Enables color for all sinks
inline void enable_colors()
{
    detail::SinkStore::get_or_create_instance().enable_colors_for_all_sinks();
}

// Disables color for all sinks
inline void disable_colors()
{
    detail::SinkStore::get_or_create_instance().disable_colors_for_all_sinks();
}

// Sets the default queue size for threads created in the future.
// Can still be overridden by allocate()
// Will NOT reallocate/touch existing thread queues, only the default is
// affected
inline void set_default_queue_size(const size_t queue_size)
{
    detail::globals::default_queue_size.store(queue_size);
}

// Initializes the backend and initializes and allocates memory for the
// thread's queue
inline void init_thread(const size_t queue_size
                        = detail::globals::default_queue_size)
{
    detail::init_thread_context(queue_size);
}

inline void set_thread_name(std::string_view name)
{
    // Since push_control_event blocks and the backend copies the name, the
    // lifetime of the passed string_view does not matter
    detail::ControlEvent event;
    event.set_thread_name
        = detail::SetThreadNameData{ .name = name.data(),
                                     .name_size = name.size() };
    detail::push_control_event(detail::ControlEventType::SetThreadName, event);
}

// Returns true if pinning was successful, false otherwise
// Only linux supported for now, so will always return false for any other
// platform
inline bool pin_backend_thread(const int cpu_id)
{
    detail::ControlEvent event;
    event.cpu_affinity = detail::CPUAffinityEventData{ cpu_id };
    return detail::push_control_event(detail::ControlEventType::CPUAffinity,
                                      event)
           == detail::ControlEventResult::Succeeded;
}

inline void
set_backend_sleep_duration(const std::chrono::system_clock::duration duration)
{
    detail::ControlEvent event;
    event.sleep_duration = detail::BackendSleepDurationEventData{ duration };
    detail::push_control_event(detail::ControlEventType::BackendSleepDuration,
                               event);
}

inline void set_diagnostic_handler(DiagnosticHandler handler)
{
    detail::diagnostics::diagnostic_handler.store(handler);
}

} // end namespace papper

// clang-format off

// Compile-time level filtering
// Define PAPPER_MIN_LEVEL as one of these before including this header
#define PAPPER_LEVEL_TRACE 0
#define PAPPER_LEVEL_DEBUG 1
#define PAPPER_LEVEL_INFO  2
#define PAPPER_LEVEL_WARN  3
#define PAPPER_LEVEL_ERROR 4

#ifndef PAPPER_MIN_LEVEL
#define PAPPER_MIN_LEVEL PAPPER_LEVEL_TRACE
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_TRACE
#define PAPPER_TRACE(fmt_str, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Trace, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_TRACE_B(fmt_str, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Trace, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_TRACE(...) (void)0 
#define PAPPER_TRACE_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_DEBUG
#define PAPPER_DEBUG(fmt_str, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Debug, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_DEBUG_B(fmt_str, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Debug, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_DEBUG(...) (void)0
#define PAPPER_DEBUG_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_INFO
#define PAPPER_INFO(fmt_str, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Info, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_INFO_B(fmt_str, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Info, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_INFO(...) (void)0
#define PAPPER_INFO_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_WARN
#define PAPPER_WARN(fmt_str, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Warn, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_WARN_B(fmt_str, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Warn, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_WARN(...) (void)0
#define PAPPER_WARN_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_ERROR
#define PAPPER_ERROR(fmt_str, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Error, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_ERROR_B(fmt_str, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Error, fmt_str __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_ERROR(...) (void)0
#define PAPPER_ERROR_B(...) (void)0
#endif

// Shorter names
#ifdef PAPPER_DEFINE_SHORT_NAMES
#define LOG_TRACE(fmt_str, ...) \
    PAPPER_TRACE(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_INFO(fmt_str, ...) \
    PAPPER_INFO(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_DEBUG(fmt_str, ...) \
    PAPPER_DEBUG(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_WARN(fmt_str, ...) \
    PAPPER_WARN(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_ERROR(fmt_str, ...) \
    PAPPER_ERROR(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_TRACE_B(fmt_str, ...) \
    PAPPER_TRACE_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_INFO_B(fmt_str, ...) \
    PAPPER_INFO_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_DEBUG_B(fmt_str, ...) \
    PAPPER_DEBUG_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_WARN_B(fmt_str, ...) \
    PAPPER_WARN_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define LOG_ERROR_B(fmt_str, ...) \
    PAPPER_ERROR_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)
#endif

// Very short names
#ifdef PAPPER_DEFINE_VERY_SHORT_NAMES
#define TRACE(fmt_str, ...) \
    PAPPER_TRACE(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define INFO(fmt_str, ...) \
    PAPPER_INFO(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define DEBUG(fmt_str, ...) \
    PAPPER_DEBUG(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define WARN(fmt_str, ...) \
    PAPPER_WARN(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define ERROR(fmt_str, ...) \
    PAPPER_ERROR(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define TRACE_B(fmt_str, ...) \
    PAPPER_TRACE_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define INFO_B(fmt_str, ...) \
    PAPPER_INFO_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define DEBUG_B(fmt_str, ...) \
    PAPPER_DEBUG_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define WARN_B(fmt_str, ...) \
    PAPPER_WARN_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)

#define ERROR_B(fmt_str, ...) \
    PAPPER_ERROR_B(fmt_str  __VA_OPT__(, ) __VA_ARGS__)
#endif

// clang-format on
