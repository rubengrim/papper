#pragma once

#include <cstdint>

namespace papper
{

enum LogLevel : uint8_t
{
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    Fatal,
};

}
