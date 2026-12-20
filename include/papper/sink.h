#pragma once

#include <fmt/format.h>

#include <functional>

#include "papper/color.h"
#include "papper/detail/filter_core.h"
#include "papper/detail/pattern.h"
#include "papper/level.h"
#include "papper/log_event.h"
#include "papper/util.h"

namespace papper::detail
{

class SinkStore;
class Backend;

}

namespace papper
{

class Sink
{
    friend class detail::SinkStore;
    friend class detail::Backend;

  public:
    Sink() {}

    uint32_t get_id() const
    {
        return _id;
    }

    /* Public thread safe configuration functions */

    void set_min_level(LogLevel level)
    {
        run_on_backend(
            [](void* self, void* level, void*) {
                ((Sink*)self)->_min_level = *(LogLevel*)level;
            },
            this,
            &level,
            nullptr);
    }

    void set_filter(detail::FilterFn filter_fn)
    {
        run_on_backend(
            [](void* self, void* fn, void*) {
                ((Sink*)self)->_filter_fn = std::move(*(detail::FilterFn*)fn);
            },
            this,
            &filter_fn,
            nullptr);
    }

    template <detail::FilterExpression Expr>
    void set_filter(Expr filter_expr)
    {
        set_filter([filter_expr](const LogEventData& event) {
            return filter_expr.evaluate(event);
        });
    }

    void clear_filter()
    {
        run_on_backend([](void* self,
                          void*,
                          void*) { ((Sink*)self)->_filter_fn = nullptr; },
                       this,
                       nullptr,
                       nullptr);
    }

    template <detail::StaticString PatternStr, size_t MaxFields = 16,
              size_t MaxFmtStrLen = 1000>
    auto set_pattern()
    {
        set_pattern(
            std::make_unique<detail::PatternFormatter<PatternStr,
                                                      MaxFields,
                                                      MaxFmtStrLen> >());
    }

    void set_colors(const ColorConfig& colors)
    {
        run_on_backend(
            [](void* self, void* colors, void*) {
                ((Sink*)self)->_colors = *(ColorConfig*)colors;
            },
            this,
            (void*)&colors,
            nullptr);
    }

    void enable_colors()
    {
        run_on_backend([](void* self,
                          void*,
                          void*) { ((Sink*)self)->_colors_enabled = true; },
                       this,
                       nullptr,
                       nullptr);
    }

    void disable_colors()
    {
        run_on_backend([](void* self,
                          void*,
                          void*) { ((Sink*)self)->_colors_enabled = false; },
                       this,
                       nullptr,
                       nullptr);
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
    /* Helpers to be used in write(): */

    void format_log_event_to(std::string& dest, const LogEventData& event,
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
     * derived sink classes: */

    // Applies filters and calls write()
    // This is meant to be the only entry point for a message into a sink and
    // is called by the backend
    void try_write(const LogEventData& message)
    {
        if (message.level >= _min_level
            && (_filter_fn == nullptr || _filter_fn(message)))
        {
            write(message);
        }
    }

    // Must be called by SinkStore after this sink has been constructed to set
    // defaults
    void init_common_sink_members(
        const uint32_t id, LogLevel min_level, detail::FilterFn filter_fn,
        std::unique_ptr<detail::PatternFormatterBase> pattern,
        const ColorConfig& colors, bool colors_enabled)
    {
        _id = id;
        _min_level = min_level;
        _filter_fn = filter_fn;
        _pattern_formatter = std::move(pattern);
        _colors = colors;
        _colors_enabled = colors_enabled;
    }

    // Private overload for set_pattern() which takes an already created
    // formatter
    // Called by SinkStore
    void set_pattern(std::unique_ptr<detail::PatternFormatterBase> formatter)
    {
        detail::PatternFormatterBase* formatter_raw = formatter.release();

        detail::ControlEventResult result = run_on_backend(
            [](void* self, void* formatter, void*) {
                // The sink takes ownership of the formatter pointer
                std::unique_ptr<detail::PatternFormatterBase> formatter_unique{
                    (detail::PatternFormatterBase*)formatter
                };
                ((Sink*)self)->_pattern_formatter
                    = std::move(formatter_unique);
            },
            this,
            formatter_raw,
            nullptr);

        if (result == detail::ControlEventResult::NotProcessed)
        {
            // Callback never ran so the backend never took ownership of the
            // formatter and we need to delete it
            delete formatter_raw;
        }
    }

  protected:
    // These are initialized by SinkStore via init_common_sink_members()
    uint32_t _id;
    LogLevel _min_level;
    detail::FilterFn _filter_fn;
    std::unique_ptr<detail::PatternFormatterBase> _pattern_formatter;
    ColorConfig _colors;
    bool _colors_enabled;
};

}
