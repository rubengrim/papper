#pragma once

#include <concepts>
#include <memory>
#include <mutex>
#include <string_view>

#include "diagnostics.h"
#include "papper/detail/color.h"
#include "papper/detail/level.h"
#include "papper/detail/pattern.h"
#include "sink_base.h"

#define PAPPER_MAX_NUM_SINKS 64

namespace papper
{

using SinkRef = std::shared_ptr<detail::SinkBase>;

}

namespace papper::detail
{

template <typename... Sinks>
    requires(std::is_same_v<Sinks, SinkRef> && ...)
inline uint64_t pack_sinks_into_id_mask(Sinks... sinks)
{
    uint64_t mask = 0;
    ((mask |= 1u << sinks->get_id()), ...);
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
        requires std::derived_from<SinkT, SinkBase>
    SinkRef get_or_create_sink(std::string_view name, ConstructionArgs... args)
    {
        std::lock_guard<std::mutex> guard{ _modify_lock };

        const uint32_t n_sinks = _n_sinks.load();
        std::shared_ptr<SinkBase> sink = try_get_sink_by_name(name, n_sinks);
        if (sink != nullptr)
        {
            // TODO: This returned sink might be of a different type than what
            // was asked for
            return sink;
        }

        if (n_sinks + 1 > PAPPER_MAX_NUM_SINKS)
        {
            diagnostics::report(
                DiagnosticLevel::Warning,
                fmt::format("Failed to create sink '{}' because the maximum "
                            "number of sinks (= {}) has been reached. Set "
                            "PAPPER_MAX_NUM_SINKS to a higher value.",
                            name,
                            PAPPER_MAX_NUM_SINKS)
                    .c_str());
            return nullptr;
        }

        // Construct the sink
        SinkRef new_sink = std::make_shared<SinkT>(args...);
        const uint32_t new_sink_id = n_sinks;
        new_sink->init(new_sink_id,
                       _pattern_default->clone(),
                       _colors_default,
                       _colors_enabled_default);

        _sinks[n_sinks] = new_sink;
        _sink_names[n_sinks] = std::string{ name };

        _n_sinks.store(n_sinks + 1);

        return new_sink;
    }

    SinkRef get_sink_by_id(const uint32_t id) const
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
            [&](SinkBase& sink) { sink.set_min_level(level); });
    }

    // Sets the pattern formatter for all sinks and also the default for sinks
    // created in the future
    void set_pattern_for_all_sinks(
        std::unique_ptr<PatternFormatterBase> pattern_formatter)
    {
        update_default_and_apply_to_all_sinks(
            [&] { _pattern_default = pattern_formatter->clone(); },
            [&](SinkBase& sink) {
                sink.set_pattern(pattern_formatter->clone());
            });
    }

    // Sets the colors for all sinks and also the default for sinks created in
    // the future
    void set_colors_for_all_sinks(const ColorConfig& colors)
    {
        update_default_and_apply_to_all_sinks(
            [&] { _colors_default = colors; },
            [&](SinkBase& sink) { sink.set_colors(colors); });
    }

    // Enables colors for all sinks and also the default for sinks created in
    // the future
    void enable_colors_for_all_sinks()
    {
        update_default_and_apply_to_all_sinks(
            [&] { _colors_enabled_default = true; },
            [](SinkBase& sink) { sink.enable_colors(); });
    }

    // Disables colors for all sinks and also the default for sinks created in
    // the future
    void disable_colors_for_all_sinks()
    {
        update_default_and_apply_to_all_sinks(
            [&] { _colors_enabled_default = false; },
            [](SinkBase& sink) { sink.disable_colors(); });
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

    SinkRef try_get_sink_by_name(std::string_view name,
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
        _pattern_default = std::make_unique<PatternFormatter<
            "{color:level}[{date:Ymd-} {time:HMSus}] {level:padded} "
            "{color:underline}{file}:{line}{color:reset} "
            "{color:level}{message}{color:reset}">>();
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
    SinkRef _sinks[PAPPER_MAX_NUM_SINKS];

    LogLevel _min_level_default;
    std::unique_ptr<PatternFormatterBase> _pattern_default;
    ColorConfig _colors_default;
    bool _colors_enabled_default;
};

}
