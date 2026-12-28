#include "papper/papper.h"
#include <memory>

namespace papper
{

std::shared_ptr<ConsoleSink> get_default_sink()
{
    return papper::get_or_create_sink<ConsoleSink>("papper_default_sink");
}

void register_sink(std::shared_ptr<Sink> sink)
{
    if (sink == nullptr)
    {
        detail::diagnostics::report(diagnostics::DiagnosticLevel::Warning,
                                    "Called register_sink() with a sink that "
                                    "is nullptr. Ignoring the call.");
        return;
    }

    std::vector<std::shared_ptr<Sink>> sink_vector = { sink };

    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sinks = &sink_vector };
    detail::push_control_event(detail::ControlEventType::RegisterSink, event);
}

void unregister_sink(std::shared_ptr<Sink> sink)
{
    if (sink == nullptr)
    {
        detail::diagnostics::report(
            diagnostics::DiagnosticLevel::Warning,
            "Called unregister_sink() with a sink that "
            "is nullptr. Ignoring the call.");
        return;
    }

    std::vector<std::shared_ptr<Sink>> sink_vector = { sink };

    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sinks = &sink_vector };
    detail::push_control_event(detail::ControlEventType::UnregisterSink,
                               event);
}

void remove_sink(std::shared_ptr<Sink> sink)
{
    if (sink == nullptr)
    {
        detail::diagnostics::report(diagnostics::DiagnosticLevel::Warning,
                                    "Called remove_sink() with a sink that "
                                    "is nullptr. Ignoring the call.");
        return;
    }

    std::vector<std::shared_ptr<Sink>> sink_vector = { sink };

    // Unregister the sink from the backend before removing it from the store
    detail::ControlEvent event;
    event.sink = detail::SinkEventData{ .sinks = &sink_vector };
    detail::push_control_event(detail::ControlEventType::UnregisterSink,
                               event);

    detail::SinkStore::get_or_create_instance().remove_sink(*sink);
}

void set_min_level(const LogLevel level)
{
    detail::SinkStore::get_or_create_instance().set_min_level_for_all_sinks(
        level);
}

void set_filter(FilterFn filter_fn)
{
    detail::SinkStore::get_or_create_instance().set_filter_for_all_sinks(
        filter_fn);
}

void clear_filter()
{
    detail::SinkStore::get_or_create_instance().clear_filter_for_all_sinks();
}

void set_colors(const ColorConfig& colors)
{
    detail::SinkStore::get_or_create_instance().set_colors_for_all_sinks(
        colors);
}

void enable_colors()
{
    detail::SinkStore::get_or_create_instance().enable_colors_for_all_sinks();
}

void disable_colors()
{
    detail::SinkStore::get_or_create_instance().disable_colors_for_all_sinks();
}

void clear_exclusivity(const Tag& tag)
{
    detail::ControlEvent event;
    event.tag_exclusivity.tag_id = tag.id();
    event.tag_exclusivity.sink_ids = nullptr;
    detail::push_control_event(detail::ControlEventType::ClearTagExclusivity,
                               event);
}

void init_thread(const size_t queue_size)
{
    detail::init_thread_context(queue_size);
}

void set_default_queue_size(const size_t queue_size)
{
    detail::globals::default_queue_size.store(queue_size);
}

void set_thread_name(std::string_view name)
{
    // Since push_control_event blocks and the backend copies the name, the
    // lifetime of the passed string_view does not matter
    detail::ControlEvent event;
    event.set_thread_name
        = detail::SetThreadNameEventData{ .name = name.data(),
                                          .name_size = name.size() };
    detail::push_control_event(detail::ControlEventType::SetThreadName, event);
}

void set_backend_flush_interval(std::chrono::nanoseconds interval)
{
    if (interval.count() < 0)
    {
        detail::diagnostics::report(diagnostics::DiagnosticLevel::Warning,
                                    "Called set_backend_flush_interval() with "
                                    "a negative interval. Clamping to 0.");
        interval = std::chrono::nanoseconds::zero();
    }

    detail::ControlEvent event;
    event.flush_interval = detail::FlushIntervalEventData{ interval };
    detail::push_control_event(detail::ControlEventType::FlushInterval, event);
}

void set_backend_sleep_duration(std::chrono::nanoseconds duration)
{
    if (duration.count() < 0)
    {
        detail::diagnostics::report(diagnostics::DiagnosticLevel::Warning,
                                    "Called set_backend_sleep_duration() with "
                                    "a negative duration. Clamping to 0.");
        duration = std::chrono::nanoseconds::zero();
    }

    detail::ControlEvent event;
    event.sleep_duration = detail::SleepDurationEventData{ duration };
    detail::push_control_event(detail::ControlEventType::SleepDuration, event);
}

void set_backend_clock_resync_interval(std::chrono::nanoseconds interval)
{
    if (interval.count() < 0)
    {
        detail::diagnostics::report(
            diagnostics::DiagnosticLevel::Warning,
            "Called set_backend_clock_resync_interval() with a negative "
            "interval. Clamping to 0.");
        interval = std::chrono::nanoseconds::zero();
    }

    detail::ControlEvent event;
    event.clock_resync = detail::ClockResyncIntervalEventData{ interval };
    detail::push_control_event(detail::ControlEventType::ClockResyncInterval,
                               event);
}

bool pin_backend_thread(const int cpu_id)
{
    detail::ControlEvent event;
    event.cpu_affinity = detail::CPUAffinityEventData{ cpu_id };
    return detail::push_control_event(detail::ControlEventType::CPUAffinity,
                                      event)
           == detail::ControlEventResult::Succeeded;
}

void flush()
{
    // Has no data, but is still copied into the queue
    detail::ControlEvent event{};
    detail::push_control_event(detail::ControlEventType::Flush, event);
}

}

namespace papper::diagnostics
{

void set_diagnostic_handler(diagnostics::DiagnosticHandler handler)
{
    detail::diagnostics::diagnostic_handler.store(handler);
}

}
