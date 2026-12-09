#pragma once

#include <fmt/format.h>
#include <memory>

#include "color.h"
#include "control_events.h"
#include "level.h"
#include "pattern.h"

namespace papper::detail
{

class Sink
{
    friend class SinkStore;
    friend class Backend;

  public:
    Sink() {}

    uint32_t get_id() const
    {
        return _id;
    }

    /* Public thread safe configuration functions */

    void set_min_level(LogLevel level)
    {
        LogLevel* level_ptr = new LogLevel{ level };
        ControlEvent event;
        event.callback_event = CallbackEventData{
            .cb = [](void* self,
                     void* level,
                     void*) { ((Sink*)self)->_min_level = *(LogLevel*)level; },
            .arg1 = this,
            .arg2 = level_ptr,
            .arg3 = nullptr,
        };

        push_control_event(ControlEventType::Callback, event);
        delete level_ptr;
    }

    template <StaticString PatternStr, size_t MaxFields = 16,
              size_t MaxFmtStrLen = 1000>
    auto set_pattern()
    {
        set_pattern(std::make_unique<
                    PatternFormatter<PatternStr, MaxFields, MaxFmtStrLen>>());
    }

    void set_colors(const ColorConfig& colors)
    {
        ColorConfig* colors_ptr = new ColorConfig{ colors };
        ControlEvent event;
        event.callback_event = CallbackEventData{
            .cb =
                [](void* self, void* colors, void*) {
                    ((Sink*)self)->_colors = *(ColorConfig*)colors;
                },
            .arg1 = this,
            .arg2 = colors_ptr,
            .arg3 = nullptr,
        };

        push_control_event(ControlEventType::Callback, event);
        delete colors_ptr;
    }

    void enable_colors()
    {
        ControlEvent event;
        event.callback_event = CallbackEventData{
            .cb = [](void* self,
                     void*,
                     void*) { ((Sink*)self)->_colors_enabled = true; },
            .arg1 = this,
            .arg2 = nullptr,
            .arg3 = nullptr,
        };

        push_control_event(ControlEventType::Callback, event);
    }

    void disable_colors()
    {
        ControlEvent event;
        event.callback_event = CallbackEventData{
            .cb = [](void* self,
                     void*,
                     void*) { ((Sink*)self)->_colors_enabled = false; },
            .arg1 = this,
            .arg2 = nullptr,
            .arg3 = nullptr,
        };

        push_control_event(ControlEventType::Callback, event);
    }

  private:
    /* Members that can/must be overriden/defined by derived sink classes */

    virtual void write(const LogEventData&) = 0;

    virtual void flush() = 0;

    // Called by SinkStore after construction to see if the sink has a valid
    // state or not
    //
    // Return false to make get_or_create_sink() reject the sink and
    // return a nullptr instead of the sink pointer
    //
    // The reason for the sink being invalid can be written to the passed
    // string
    virtual bool is_valid(std::string& reason) const
    {
        (void)reason;
        return true;
    }

    // Can be overridden to signal that this sink supports colored output
    virtual bool supports_colors() const
    {
        return false;
    }

  protected:
    /* Helpers to be used in write() */

    void format_log_event(const LogEventData& event, std::string& dest,
                          const bool format_with_colors)
    {
        if (format_with_colors)
        {
            _pattern_formatter->format(event, dest, _colors);
        }
        else
        {
            _pattern_formatter->format(event, dest);
        }
    }

  private:
    /* Called internally by papper, can not be accessed or overridden by
     * derived sink classes */

    // Applies level and tag filters and calles write()
    // This should be the only entry point for a message into a sink and is
    // called by the backend
    void try_write(const LogEventData& message)
    {
        if (message.level >= _min_level)
        {
            write(message);
        }
    }

    // Must be called by SinkStore after this sink has been constructed to set
    // defaults
    void init_common_sink_members(
        const uint32_t id, LogLevel min_level,
        std::unique_ptr<PatternFormatterBase> pattern,
        const ColorConfig& colors, bool colors_enabled)
    {
        _id = id;
        _min_level = min_level;
        _pattern_formatter = std::move(pattern);
        _colors = colors;
        _colors_enabled = colors_enabled;
    }

    // Private overload for set_pattern() which takes an already created
    // formatter
    // Called by SinkStore
    void set_pattern(std::unique_ptr<PatternFormatterBase> formatter)
    {
        PatternFormatterBase* formatter_raw = formatter.release();

        ControlEvent event;
        event.callback_event = CallbackEventData{
            .cb =
                [](void* self, void* formatter, void*) {
                    // The sink takes ownership of the formatter pointer
                    std::unique_ptr<PatternFormatterBase> formatter_unique{ (
                        PatternFormatterBase*)formatter };
                    ((Sink*)self)->_pattern_formatter
                        = std::move(formatter_unique);
                },
            .arg1 = this,
            .arg2 = formatter_raw,
            .arg3 = nullptr
        };

        if (push_control_event(ControlEventType::Callback, event)
            == ControlEventResult::NotProcessed)
        {
            // Callback never ran so we need to delete the memory
            delete formatter_raw;
        }
    }

  protected:
    // These are initialized in init() by SinkStore
    uint32_t _id;
    LogLevel _min_level;
    std::unique_ptr<PatternFormatterBase> _pattern_formatter;
    ColorConfig _colors;
    bool _colors_enabled;
};

}
