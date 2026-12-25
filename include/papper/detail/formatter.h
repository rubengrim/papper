#pragma once

#include <string>

#include "papper/color.h"
#include "papper/log_event.h"

namespace papper::detail
{

// Formats a log event and appends it to a string, including the newline at the
// end
//
// Formatters are only called from the backend thread, so mutable members don't
// need any synchronization. papper::set_formatter() shares one formatter
// between all sinks, so use Sink::set_formatter() to give each sink its own if
// the formatter has state that affects the output
class Formatter
{
  public:
    virtual ~Formatter() = default;

    virtual void format(const LogEventData& data, std::string& out) const = 0;

    virtual void format_colored(const LogEventData& data, std::string& out,
                                const ColorConfig& colors) const
        = 0;
};

}
