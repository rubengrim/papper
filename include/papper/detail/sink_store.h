#pragma once

#include <concepts>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "papper/color.h"
#include "papper/detail/filter_core.h"
#include "papper/diagnostics.h"
#include "papper/formatter.h"
#include "papper/level.h"
#include "papper/sink.h"

namespace papper::detail
{

class SinkStore
{
  public:
    static SinkStore& get_or_create_instance();

    SinkStore(const SinkStore&) = delete;
    SinkStore(SinkStore&&) = delete;
    SinkStore& operator=(const SinkStore&) = delete;
    SinkStore& operator=(SinkStore&&) = delete;

    // Can be called by any thread
    template <typename SinkT, typename... ConstructionArgs>
        requires std::derived_from<SinkT, Sink>
    std::shared_ptr<SinkT> get_or_create_sink(const std::string& name,
                                              ConstructionArgs... args)
    {
        std::lock_guard<std::mutex> guard{ _modify_lock };

        if (_sinks.contains(name))
        {
            std::shared_ptr<Sink> sink = _sinks[name];

            auto& ref = *sink.get(); // Moved outside if to silence warning
            if (typeid(ref) != typeid(SinkT))
            {
                diagnostics::report(
                    papper::diagnostics::DiagnosticLevel::Warning,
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

        // Construct the sink
        std::shared_ptr<SinkT> new_sink = std::make_shared<SinkT>(args...);
        const auto known_id = _sink_ids.find(name);
        const SinkId id = known_id != _sink_ids.end()
                              ? known_id->second
                              : (SinkId)_sink_ids.size();
        new_sink->init_common_sink_members(id,
                                           _min_level_default,
                                           _filter_fn_default,
                                           _formatter_default,
                                           _colors_default,
                                           _colors_enabled_default);

        std::string reason = "";
        if (!((Sink*)(new_sink.get()))->is_valid(reason))
        {
            diagnostics::report(papper::diagnostics::DiagnosticLevel::Error,
                                "Failed to create sink '%.*s' because it "
                                "reported an invalid state: %s",
                                (int)name.size(),
                                name.data(),
                                reason.c_str());
            return nullptr;
        }

        _sinks[name] = new_sink;
        _sink_ids.try_emplace(name, id);
        return new_sink;
    }

    // Does nothing if the sink is not in the store
    //
    // The caller must hold a pointer to the sink, so that it isn't destroyed
    // while _modify_lock is held
    void remove_sink(const Sink& sink)
    {
        std::lock_guard<std::mutex> guard{ _modify_lock };

        std::erase_if(_sinks, [&sink](const auto& e) {
            return e.second.get() == &sink;
        });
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
    void set_filter_for_all_sinks(FilterFn filter_fn)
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
    void set_formatter_for_all_sinks(std::shared_ptr<Formatter> formatter)
    {
        update_default_and_apply_to_all_sinks(
            [&] { _formatter_default = formatter; },
            [&](Sink& sink) { sink.set_formatter(formatter); });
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
    // default values and making a copy of the sink pointers, and releases it
    // before configuring the sinks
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

        // Update defaults and copy sink pointers to a local vector while
        // holding _modify_lock
        std::vector<std::shared_ptr<Sink>> sinks_copy;
        {
            std::lock_guard<std::mutex> modify_guard{ _modify_lock };
            update_default();
            for (auto& sink : _sinks)
            {
                sinks_copy.push_back(sink.second);
            }
        }

        // Apply the new config to the local copy of sink pointers
        // _modify_lock is released by now
        for (std::shared_ptr<Sink>& sink : sinks_copy)
        {
            apply_to_sink(*sink);
        }
    }

    SinkStore();

  private:
    std::unordered_map<std::string, std::shared_ptr<Sink>> _sinks;
    // The id of every sink name that has ever been used. Names are never
    // removed from here, so that tag exclusivity rules (which refer to ids)
    // still apply if a sink is removed and then created again
    std::unordered_map<std::string, SinkId> _sink_ids;

    // Must aquire while modifying _sinks and _sink_ids, and while
    // changing defaults
    std::mutex _modify_lock;
    // See update_default_and_apply_to_all_sinks()
    std::mutex _config_lock;

    // Defaults, these are applied to every new sink that is created
    LogLevel _min_level_default;
    FilterFn _filter_fn_default;
    std::shared_ptr<const Formatter> _formatter_default;
    ColorConfig _colors_default;
    bool _colors_enabled_default;
};

}
