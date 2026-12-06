#pragma once

#include <fmt/format.h>
#include <memory>

#include "papper/detail/color.h"
#include "papper/detail/control_events.h"
#include "papper/detail/level.h"
#include "papper/detail/pattern.h"

namespace papper::detail
{

class SinkBase
{
    friend class SinkStore;

  public:
    SinkBase() {}

    uint32_t get_id() const
    {
        return _id;
    }

    virtual void write(const MessageData&) = 0;
    virtual void flush() = 0;

    void set_min_level(LogLevel level)
    {
        LogLevel* level_ptr = new LogLevel{ level };
        ControlEvent event;
        event.callback_event = CallbackEventData{
            .cb =
                [](void* self, void* level, void*) {
                    ((SinkBase*)self)->_min_level = *(LogLevel*)level;
                },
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
                    ((SinkBase*)self)->_colors = *(ColorConfig*)colors;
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
                     void*) { ((SinkBase*)self)->_colors_enabled = true; },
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
                     void*) { ((SinkBase*)self)->_colors_enabled = false; },
            .arg1 = this,
            .arg2 = nullptr,
            .arg3 = nullptr,
        };

        push_control_event(ControlEventType::Callback, event);
    }

  private:
    // Must be called by SinkStore after this sink has been constructed to set
    // defaults
    void init(const uint32_t id, std::unique_ptr<PatternFormatterBase> pattern,
              const ColorConfig& colors, bool colors_enabled)
    {
        _id = id;
        _pattern_formatter = std::move(pattern);
        _colors = colors;
        _colors_enabled = colors_enabled;
    }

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
                    ((SinkBase*)self)->_pattern_formatter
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
    // These are initialized by init() from SinkStore
    uint32_t _id;
    LogLevel _min_level;
    std::unique_ptr<PatternFormatterBase> _pattern_formatter;
    ColorConfig _colors;
    bool _colors_enabled;
};

class ConsoleSink : public SinkBase
{
    void write(const MessageData& data) override
    {
        if (data.level >= _min_level)
        {
            _pattern_formatter->format(
                data, _colors, _colors_enabled, _buffer);
            _buffer.push_back('\n');
            flush();
        }
    }

    void flush() override
    {
        fwrite(_buffer.data(), 1, _buffer.size(), stdout);
        fflush(stdout);
        _buffer.clear();
    }

  private:
    Buffer _buffer;
};

}
