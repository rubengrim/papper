#pragma once

#include <string>

#include "papper/color.h"
#include "papper/log_event.h"

namespace papper
{

// Formats a log event and appends it to a string (also responsible for
// including a newline at the end)
//
// A formatter can hold state via members marked mutable, but note that sinks
// might share the same Formatter instance so the state isn't guaranteed to be
// unique per sink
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
