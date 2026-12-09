#pragma once

#include <atomic>
#include <cstdarg>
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
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
inline void report(DiagnosticLevel level, const char* fmt_str, ...) noexcept
{
#ifndef PAPPER_DISABLE_DIAGNOSTICS
    char message[512];
    va_list args;
    va_start(args, fmt_str);
    std::vsnprintf(message, sizeof(message), fmt_str, args);
    va_end(args);

    if (auto h = diagnostic_handler.load(std::memory_order_acquire))
        h(level, message);
#endif
}

}
