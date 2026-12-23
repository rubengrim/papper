#pragma once

#include <bitset>
#include <concepts>
#include <memory>
#include <mutex>
#include <string_view>

#include "papper/color.h"
#include "papper/detail/diagnostics.h"
#include "papper/detail/filter_core.h"
#include "papper/detail/pattern.h"
#include "papper/level.h"
#include "papper/sink.h"

namespace papper::detail
{

template <typename... SinkTs>
    requires(std::derived_from<SinkTs, Sink> && ...)
inline std::bitset<PAPPER_MAX_NUM_SINKS>
pack_sinks_into_id_mask(std::shared_ptr<SinkTs>... sinks)
{
    std::bitset<PAPPER_MAX_NUM_SINKS> mask = 0;
    const std::bitset<PAPPER_MAX_NUM_SINKS> one{ 1 };
    ((mask |= (one << sinks->get_id())), ...);
    return mask;
}

class SinkStore
{
  public:
    static SinkStore& get_or_create_instance()
    {
        static SinkStore* instance = new SinkStore{};
        return *instance;
    }

    SinkStore(const SinkStore&) = delete;
    SinkStore(SinkStore&&) = delete;
    SinkStore& operator=(const SinkStore&) = delete;
    SinkStore& operator=(SinkStore&&) = delete;

    // Can be called by any thread
    template <typename SinkT, typename... ConstructionArgs>
        requires std::derived_from<SinkT, Sink>
    std::shared_ptr<SinkT> get_or_create_sink(std::string_view name,
                                              ConstructionArgs... args)
    {
        std::lock_guard<std::mutex> guard{ _modify_lock };

        const uint32_t n_sinks = _n_sinks.load();
        std::shared_ptr<Sink> sink = try_get_sink_by_name(name, n_sinks);
        if (sink.get() != nullptr)
        {
            auto& ref = *sink.get(); // Moved outside if to silence warning
            if (typeid(ref) != typeid(SinkT))
            {
                diagnostics::report(
                    DiagnosticLevel::Warning,
                    "Tried to create a sink with name '%.*s' and typeid %s, "
                    "but a sink with the same name but typeid %s already "
                    "exists. A new sink will not be created (returning "
                    "nullptr).",
                    (int)name.size(),
                    name.data(),
                    typeid(SinkT).name(),
                    typeid(ref).name());
                return nullptr;
            }

            return std::static_pointer_cast<SinkT>(sink);
        }

        if (n_sinks + 1 > PAPPER_MAX_NUM_SINKS)
        {
            diagnostics::report(
                DiagnosticLevel::Warning,
                "Failed to create sink '%.*s' because the maximum "
                "number of sinks (= %d) has been reached.",
                (int)name.size(),
                name.data(),
                PAPPER_MAX_NUM_SINKS);
            return nullptr;
        }

        // Construct the sink
        std::shared_ptr<SinkT> new_sink = std::make_shared<SinkT>(args...);
        const uint32_t new_sink_id = n_sinks;
        new_sink->init_common_sink_members(new_sink_id,
                                           _min_level_default,
                                           _filter_fn_default,
                                           _pattern_default->clone(),
                                           _colors_default,
                                           _colors_enabled_default);

        std::string reason = "";
        if (!((Sink*)(new_sink.get()))->is_valid(reason))
        {
            diagnostics::report(DiagnosticLevel::Error,
                                "Failed to create sink '%.*s' because it "
                                "reported an invalid state: %s",
                                (int)name.size(),
                                name.data(),
                                reason.c_str());
            return nullptr;
        }

        _sinks[n_sinks] = new_sink;
        _sink_names[n_sinks] = std::string{ name };

        _n_sinks.store(n_sinks + 1);

        return new_sink;
    }

    std::shared_ptr<Sink> get_sink_by_id(const uint32_t id) const
    {
        const uint32_t n_sinks = _n_sinks.load();
        if (id >= n_sinks)
        {
            return nullptr;
        }

        return _sinks[id];
    }

    // Sets the min severity level for all sinks and also the default for sinks
    // created in the future
    void set_min_level_for_all_sinks(LogLevel level)
    {
        update_default_and_apply_to_all_sinks(
            [&] { _min_level_default = level; },
            [&](Sink& sink) { sink.set_min_level(level); });
    }

    // Sets the filter function for all sinks and also the default for sinks
    // created in the future
    void set_filter_for_all_sinks(detail::FilterFn filter_fn)
    {
        update_default_and_apply_to_all_sinks(
            [&] { _filter_fn_default = filter_fn; },
            [&](Sink& sink) { sink.set_filter(filter_fn); });
    }

    // Sets the filter function for all sinks and also the default for sinks
    // created in the future
    void clear_filter_for_all_sinks()
    {
        update_default_and_apply_to_all_sinks(
            [&] { _filter_fn_default = nullptr; },
            [&](Sink& sink) { sink.set_filter(nullptr); });
    }

    // Sets the pattern formatter for all sinks and also the default for sinks
    // created in the future
    void set_pattern_for_all_sinks(
        std::unique_ptr<PatternFormatterBase> pattern_formatter)
    {
        update_default_and_apply_to_all_sinks(
            [&] { _pattern_default = pattern_formatter->clone(); },
            [&](Sink& sink) { sink.set_pattern(pattern_formatter->clone()); });
    }

    // Sets the colors for all sinks and also the default for sinks created in
    // the future
    void set_colors_for_all_sinks(const ColorConfig& colors)
    {
        update_default_and_apply_to_all_sinks(
            [&] { _colors_default = colors; },
            [&](Sink& sink) { sink.set_colors(colors); });
    }

    // Enables colors for all sinks and also the default for sinks created in
    // the future
    void enable_colors_for_all_sinks()
    {
        update_default_and_apply_to_all_sinks(
            [&] { _colors_enabled_default = true; },
            [](Sink& sink) { sink.enable_colors(); });
    }

    // Disables colors for all sinks and also the default for sinks created in
    // the future
    void disable_colors_for_all_sinks()
    {
        update_default_and_apply_to_all_sinks(
            [&] { _colors_enabled_default = false; },
            [](Sink& sink) { sink.disable_colors(); });
    }

  private:
    // Updates a default for sinks created in the future and applies the
    // same change to every existing sink
    //
    // Since the backend aquires _modify_lock when creating the default sink,
    // if a sink is created before the backend has started, this function can't
    // hold _modify_lock while sending the sink configuration control
    // events. Therefore it only holds _modify_lock while updating the
    // default values and releases it before configuring existing sinks
    //
    // _config_lock is only used so that concurrent calls to
    // for instance papper::set_pattern() or any other global setter don't
    // interleave. It is never taken by the backend so deadlocks aren't an
    // issue
    template <typename UpdateDefaultFn, typename ApplyToSinkFn>
    void update_default_and_apply_to_all_sinks(UpdateDefaultFn update_default,
                                               ApplyToSinkFn apply_to_sink)
    {
        std::lock_guard<std::mutex> config_guard{ _config_lock };

        uint32_t n_sinks;
        {
            std::lock_guard<std::mutex> modify_guard{ _modify_lock };
            update_default();
            n_sinks = _n_sinks.load();
        }

        for (uint32_t i = 0; i < n_sinks; i++)
        {
            apply_to_sink(*_sinks[i]);
        }
    }

    std::shared_ptr<Sink> try_get_sink_by_name(std::string_view name,
                                               const uint32_t n_sinks) const
    {
        for (uint32_t i = 0; i < n_sinks; i++)
        {
            if (_sink_names[i] == name)
            {
                return _sinks[i];
            }
        }

        return nullptr;
    }

    // NOTE: Private constructor
    SinkStore()
    {
        // Set defaults
        _min_level_default = LogLevel::Trace;
        _filter_fn_default
            = nullptr; // null means all events pass through the filter
        _pattern_default = std::make_unique<PatternFormatter<
            "{color:level}[{date:Ymd-} {time:HMSus}] {level:padded} "
            "{file}:{line}{tags: *} {message}{namedfields: *}{color:reset}">>();
        _colors_default = ColorConfig{};
        _colors_enabled_default = true;
    };

  private:
    std::atomic<uint32_t> _n_sinks = 0;

    // Must aquire before adding new sink or changing defaults
    std::mutex _modify_lock;
    // See update_default_and_apply_to_all_sinks()
    std::mutex _config_lock;

    std::string _sink_names[PAPPER_MAX_NUM_SINKS];
    std::shared_ptr<Sink> _sinks[PAPPER_MAX_NUM_SINKS];

    LogLevel _min_level_default;
    detail::FilterFn _filter_fn_default;
    std::unique_ptr<PatternFormatterBase> _pattern_default;
    ColorConfig _colors_default;
    bool _colors_enabled_default;
};

}
