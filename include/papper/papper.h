#pragma once

// IWYU pragma: always_keep

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "papper/console_sink.h"
#include "papper/detail/control_event.h"
#include "papper/detail/frontend.h"
#include "papper/detail/sink_store.h"
#include "papper/diagnostics.h"
#include "papper/sink.h"
#include "papper/tag.h"

namespace papper
{

/* Sink creation and configuration */

template <typename SinkT, typename... ConstructionArgs>
    requires std::derived_from<SinkT, Sink>
std::shared_ptr<SinkT> get_or_create_sink(const std::string& name,
                                          ConstructionArgs... args)
{
    return detail::SinkStore::get_or_create_instance()
        .get_or_create_sink<SinkT>(name, args...);
}

std::shared_ptr<ConsoleSink> get_default_sink();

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
            diagnostics::DiagnosticLevel::Warning,
            "Called set_sinks() with at least one of the sinks being nullptr. "
            "Ignoring the call.");
        return;
    }

    std::vector<std::shared_ptr<Sink>> sinks_vector;
    (sinks_vector.push_back(sinks), ...);

    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sinks = &sinks_vector };
    detail::push_control_event(detail::ControlEventType::SetSinks, event);
}

void register_sink(std::shared_ptr<Sink> sink);

void unregister_sink(std::shared_ptr<Sink> sink);

// Deactivates and flushes the sink, and makes papper forget about it so its
// name can be used for a new sink. The sink is destroyed once there are no
// other pointers to it. If this call holds the last one, that happens on the
// calling thread
//
// Tags that are exclusive to the sink stay exclusive to its name, so they also
// apply to a new sink with the same name. Until there is one, events with a
// tag that is only exclusive to the removed sink are not written anywhere
void remove_sink(std::shared_ptr<Sink> sink);

void set_min_level(const LogLevel level);

void set_filter(FilterFn filter_fn);

template <detail::FilterExpression Expr>
inline void set_filter(Expr filter_expr)
{
    set_filter([filter_expr](const LogEventData& event) {
        return filter_expr.evaluate(event);
    });
}

void clear_filter();

template <typename T>
    requires std::derived_from<T, Formatter>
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
void set_colors(const ColorConfig& colors);

// Enables color for all sinks
void enable_colors();

// Disables color for all sinks
void disable_colors();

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
        detail::diagnostics::report(diagnostics::DiagnosticLevel::Warning,
                                    "Called make_exclusive() with at "
                                    "least one sink being nullptr. "
                                    "Ignoring the call.");
        return;
    }

    std::vector<uint32_t> sink_ids;
    (sink_ids.push_back(sinks->get_id()), ...);

    detail::ControlEvent event;
    event.tag_exclusivity.tag_id = tag.id();
    event.tag_exclusivity.sink_ids = &sink_ids;
    detail::push_control_event(detail::ControlEventType::SetTagExclusivity,
                               event);
}

void clear_exclusivity(const Tag& tag);

/* Thread and queue configuration */

// Initializes the backend and initializes and allocates memory for the
// thread's queue
void init_thread(const size_t queue_size
                 = detail::globals::default_queue_size);

// Sets the default queue size for threads created in the future.
// Can still be overridden by allocate()
// Will NOT reallocate/touch existing thread queues, only the default is
// affected
void set_default_queue_size(const size_t queue_size);

void set_thread_name(std::string_view name);

/* Backend configuration */

void set_backend_flush_interval(std::chrono::nanoseconds interval);

void set_backend_sleep_duration(std::chrono::nanoseconds duration);

void set_backend_clock_resync_interval(std::chrono::nanoseconds interval);

// Returns true if pinning was successful, false otherwise
// Only linux supported for now, so will always return false for any other
// platform
bool pin_backend_thread(const int cpu_id);

/* Misc */

void flush();

} // end namespace papper

namespace papper::diagnostics
{

void set_diagnostic_handler(diagnostics::DiagnosticHandler handler);

}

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
