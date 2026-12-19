#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include "papper/detail/platform.h"
#include "papper/sink.h"

namespace papper
{

class ConsoleSink final : public Sink
{
  public:
    // Defaults to stdout output
    ConsoleSink()
        : _output_file{ stdout },
          _sink_supports_colors{ get_sink_color_support() }
    {
    }

    // Can optionally provide other file descriptor, for instance stderr
    ConsoleSink(FILE* output_to)
        : _output_file{ output_to },
          _sink_supports_colors{ get_sink_color_support() }
    {
    }

    void write(const LogEventData& event) override
    {
        format_log_event_to(
            _buffer, event, _colors_enabled && _sink_supports_colors);
        _buffer.push_back('\n');
        flush();
    }

    void flush() override
    {
        fwrite(_buffer.data(), 1, _buffer.size(), _output_file);
        fflush(_output_file);
        _buffer.clear();
    }

  private:
    bool sink_is_terminal() const
    {
#if defined(PAPPER_LINUX) || defined(PAPPER_UNIX) || defined(PAPPER_APPLE)
        const int fd = fileno(_output_file);
        return fd >= 0 && isatty(fd) != 0;
#else
        // No windows support for now I can't test on there, assume it's a
        // regular file
        return false;
#endif
    }

    bool get_sink_color_support() const
    {
#if defined(PAPPER_LINUX) || defined(PAPPER_UNIX) || defined(PAPPER_APPLE)
        if (_output_file == nullptr)
            return false;

        // Check if sink is regular file
        if (!sink_is_terminal())
        {
            return false;
        }

        // Check if sink is terminal but still doesn't support color codes
        const char* term = std::getenv("TERM");
        if (term == nullptr || term[0] == '\0'
            || std::strcmp(term, "dumb") == 0)
        {
            return false;
        }

        // no-color.org
        const char* no_color = std::getenv("NO_COLOR");
        if (no_color != nullptr && no_color[0] != '\0')
        {
            return false;
        }

        return true;
#else
        // No windows support for now I can't test on there
        return false;
#endif
    }

  private:
    std::string _buffer;
    FILE* const _output_file; // stdout or stderr
    bool _sink_supports_colors;
};

}
