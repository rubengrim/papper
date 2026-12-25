#pragma once

// IWYU pragma: always_keep

#include <bitset>
#include <chrono>
#include <memory>

#include "papper/detail/backend.h"
#include "papper/detail/control_event.h"
#include "papper/detail/diagnostics.h"
#include "papper/detail/sink_store.h"
#include "papper/sink.h"
#include "papper/tag.h"

namespace papper
{

/* Sink creation and configuration */

template <typename SinkT, typename... ConstructionArgs>
    requires std::derived_from<SinkT, Sink>
std::shared_ptr<SinkT> get_or_create_sink(std::string_view name,
                                          ConstructionArgs... args)
{
    return detail::SinkStore::get_or_create_instance()
        .get_or_create_sink<SinkT>(name, args...);
}

inline auto get_default_sink()
{
    return papper::get_or_create_sink<ConsoleSink>("papper_default_sink");
}

template <typename... SinkTs>
    requires(std::derived_from<SinkTs, Sink> && ...)
inline void set_sinks(std::shared_ptr<SinkTs>... sinks)
{
    bool found_null_sink = false;
    auto check_if_null = [&found_null_sink](std::shared_ptr<Sink> sink) {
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
            "Called set_sinks() with at least one sink being nullptr. "
            "Ignoring the call.");
        return;
    }

    const std::bitset<PAPPER_MAX_NUM_SINKS> mask
        = detail::pack_sinks_into_id_mask(sinks...);
    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sink_id_mask = &mask };
    detail::push_control_event(detail::ControlEventType::SetSinks, event);
}

inline void register_sink(std::shared_ptr<Sink> sink)
{
    if (sink == nullptr)
    {
        detail::diagnostics::report(DiagnosticLevel::Warning,
                                    "Called register_sink() with a sink that "
                                    "is nullptr. Ignoring the call.");
        return;
    }

    const std::bitset<PAPPER_MAX_NUM_SINKS> mask
        = detail::pack_sinks_into_id_mask(sink);
    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sink_id_mask = &mask };
    detail::push_control_event(detail::ControlEventType::RegisterSink, event);
}

inline void unregister_sink(std::shared_ptr<Sink> sink)
{
    if (sink == nullptr)
    {
        detail::diagnostics::report(
            DiagnosticLevel::Warning,
            "Called unregister_sink() with a sink that "
            "is nullptr. Ignoring the call.");
        return;
    }

    const std::bitset<PAPPER_MAX_NUM_SINKS> mask
        = detail::pack_sinks_into_id_mask(sink);
    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sink_id_mask = &mask };
    detail::push_control_event(detail::ControlEventType::UnregisterSink,
                               event);
}

inline void set_min_level(const LogLevel level)
{
    detail::SinkStore::get_or_create_instance().set_min_level_for_all_sinks(
        level);
}

inline void set_filter(detail::FilterFn filter_fn)
{
    detail::SinkStore::get_or_create_instance().set_filter_for_all_sinks(
        filter_fn);
}

template <detail::FilterExpression Expr>
inline void set_filter(Expr filter_expr)
{
    set_filter([filter_expr](const LogEventData& event) {
        return filter_expr.evaluate(event);
    });
}

inline void clear_filter()
{
    detail::SinkStore::get_or_create_instance().clear_filter_for_all_sinks();
}

template <typename T>
    requires std::derived_from<T, detail::Formatter>
auto set_formatter(T formatter)
{
    detail::SinkStore::get_or_create_instance().set_formatter_for_all_sinks(
        std::make_shared<T>(std::move(formatter)));
}

// Sets the pattern for all sinks
template <detail::StaticString PatternStr, size_t MaxFields = 16,
          size_t MaxFmtStrLen = 1000>
auto set_formatter()
{
    detail::SinkStore::get_or_create_instance().set_formatter_for_all_sinks(
        std::make_shared<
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

/* Exclusive tags */

template <typename... SinkTs>
    requires(std::derived_from<SinkTs, Sink> && ...)
inline auto make_exclusive(const Tag& tag, std::shared_ptr<SinkTs>... sinks)
{
    static_assert(sizeof...(sinks) > 0,
                  "make_exclusive() must be called with at least one sink");

    bool found_null_sink = false;
    auto check_if_null = [&found_null_sink](std::shared_ptr<Sink> sink) {
        if (sink == nullptr)
        {
            found_null_sink = true;
        }
    };
    (check_if_null(sinks), ...);

    if (found_null_sink)
    {
        detail::diagnostics::report(DiagnosticLevel::Warning,
                                    "Called make_exclusive() with at "
                                    "least one sink being nullptr. "
                                    "Ignoring the call.");
        return;
    }

    const std::bitset<PAPPER_MAX_NUM_SINKS> mask
        = detail::pack_sinks_into_id_mask(sinks...);

    detail::ControlEvent event;
    event.tag_exclusivity.tag_id = tag.id();
    event.tag_exclusivity.sink_id_mask = &mask;
    detail::push_control_event(detail::ControlEventType::SetTagExclusivity,
                               event);
}

inline void clear_exclusivity(const Tag& tag)
{
    detail::ControlEvent event;
    event.tag_exclusivity.tag_id = tag.id();
    event.tag_exclusivity.sink_id_mask = nullptr;
    detail::push_control_event(detail::ControlEventType::ClearTagExclusivity,
                               event);
}

/* Thread and queue configuration */

// Initializes the backend and initializes and allocates memory for the
// thread's queue
inline void init_thread(const size_t queue_size
                        = detail::globals::default_queue_size)
{
    detail::init_thread_context(queue_size);
}

// Sets the default queue size for threads created in the future.
// Can still be overridden by allocate()
// Will NOT reallocate/touch existing thread queues, only the default is
// affected
inline void set_default_queue_size(const size_t queue_size)
{
    detail::globals::default_queue_size.store(queue_size);
}

inline void set_thread_name(std::string_view name)
{
    // Since push_control_event blocks and the backend copies the name, the
    // lifetime of the passed string_view does not matter
    detail::ControlEvent event;
    event.set_thread_name
        = detail::SetThreadNameEventData{ .name = name.data(),
                                          .name_size = name.size() };
    detail::push_control_event(detail::ControlEventType::SetThreadName, event);
}

/* Backend configuration */

inline void set_backend_flush_interval(std::chrono::nanoseconds interval)
{
    if (interval.count() < 0)
    {
        detail::diagnostics::report(DiagnosticLevel::Warning,
                                    "Called set_backend_flush_interval() with "
                                    "a negative interval. Clamping to 0.");
        interval = std::chrono::nanoseconds::zero();
    }

    detail::ControlEvent event;
    event.flush_interval = detail::FlushIntervalEventData{ interval };
    detail::push_control_event(detail::ControlEventType::FlushInterval, event);
}

inline void set_backend_sleep_duration(std::chrono::nanoseconds duration)
{
    if (duration.count() < 0)
    {
        detail::diagnostics::report(DiagnosticLevel::Warning,
                                    "Called set_backend_sleep_duration() with "
                                    "a negative duration. Clamping to 0.");
        duration = std::chrono::nanoseconds::zero();
    }

    detail::ControlEvent event;
    event.sleep_duration = detail::SleepDurationEventData{ duration };
    detail::push_control_event(detail::ControlEventType::SleepDuration, event);
}

inline void
set_backend_clock_resync_interval(std::chrono::nanoseconds interval)
{
    if (interval.count() < 0)
    {
        detail::diagnostics::report(
            DiagnosticLevel::Warning,
            "Called set_backend_clock_resync_interval() with a negative "
            "interval. Clamping to 0.");
        interval = std::chrono::nanoseconds::zero();
    }

    detail::ControlEvent event;
    event.clock_resync = detail::ClockResyncIntervalEventData{ interval };
    detail::push_control_event(detail::ControlEventType::ClockResyncInterval,
                               event);
}
//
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

/* Misc */

inline void flush()
{
    detail::ControlEvent event;
    detail::push_control_event(detail::ControlEventType::Flush, event);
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
#define PAPPER_LEVEL_FATAL 5

#ifndef PAPPER_MIN_LEVEL
#define PAPPER_MIN_LEVEL PAPPER_LEVEL_TRACE
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_TRACE
#define PAPPER_TRACE(arg1, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Trace, arg1 __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_TRACE_B(arg1, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Trace, arg1 __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_TRACE(...) (void)0 
#define PAPPER_TRACE_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_DEBUG
#define PAPPER_DEBUG(arg1, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Debug, arg1 __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_DEBUG_B(arg1, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Debug, arg1 __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_DEBUG(...) (void)0
#define PAPPER_DEBUG_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_INFO
#define PAPPER_INFO(arg1, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Info, arg1 __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_INFO_B(arg1, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Info, arg1 __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_INFO(...) (void)0
#define PAPPER_INFO_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_WARN
#define PAPPER_WARN(arg1, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Warn, arg1 __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_WARN_B(arg1, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Warn, arg1 __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_WARN(...) (void)0
#define PAPPER_WARN_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_ERROR
#define PAPPER_ERROR(arg1, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Error, arg1 __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_ERROR_B(arg1, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Error, arg1 __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_ERROR(...) (void)0
#define PAPPER_ERROR_B(...) (void)0
#endif

#if PAPPER_MIN_LEVEL <= PAPPER_LEVEL_FATAL
#define PAPPER_FATAL(arg1, ...) \
    PAPPER_LOG_IMPL(false, papper::LogLevel::Fatal, arg1 __VA_OPT__(, ) __VA_ARGS__)
#define PAPPER_FATAL_B(arg1, ...) \
    PAPPER_LOG_IMPL(true, papper::LogLevel::Fatal, arg1 __VA_OPT__(, ) __VA_ARGS__)
#else
#define PAPPER_FATAL(...) (void)0
#define PAPPER_FATAL_B(...) (void)0
#endif

// clang-format on
