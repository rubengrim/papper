#pragma once

#include <atomic>
#include <cstdio>

namespace papper // In outer namespace because these are user facing
{

enum class DiagnosticLevel
{
    Warning,
    Error
};

using DiagnosticHandler = void (*)(DiagnosticLevel, const char* msg) noexcept;

}

namespace papper::detail::diagnostics
{

inline void default_diagnostic_handler(DiagnosticLevel lvl,
                                       const char* msg) noexcept
{
    std::fprintf(stderr,
                 "[papper %s] %s\n",
                 lvl == DiagnosticLevel::Warning ? "warning" : "error",
                 msg);
}

inline std::atomic<DiagnosticHandler> diagnostic_handler
    = default_diagnostic_handler;

// Reports a message to the diagnostic handler (stderr by default)
// Used for internal papper warnings/errors
inline void report(DiagnosticLevel level, const char* message) noexcept
{
#ifndef PAPPER_DISABLE_DIAGNOSTICS
    if (auto h = diagnostic_handler.load(std::memory_order_acquire))
        h(level, message);
#endif
}

// (overload with formatting)
// Reports a message to the diagnostic handler (stderr by default)
// Used for internal papper warnings/errors
// Formatting is done with snprintf() to avoid exceptions
template <typename... FormatArgs>
inline void report(DiagnosticLevel level, const char* fmt_str,
                   FormatArgs... args) noexcept
{
#ifndef PAPPER_DISABLE_DIAGNOSTICS
    char message[512];
    std::snprintf(message, sizeof(message), fmt_str, args...);
    if (auto h = diagnostic_handler.load(std::memory_order_acquire))
        h(level, message);
#endif
}

}
