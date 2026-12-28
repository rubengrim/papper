#pragma once

#include <atomic>

namespace papper::diagnostics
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

void default_diagnostic_handler(::papper::diagnostics::DiagnosticLevel lvl,
                                const char* msg) noexcept;

extern std::atomic<::papper::diagnostics::DiagnosticHandler>
    diagnostic_handler;

// Reports a message to the diagnostic handler (stderr by default)
// Used for internal papper warnings/errors
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 2, 3)))
#endif
void report(::papper::diagnostics::DiagnosticLevel level, const char* fmt_str, ...) noexcept;

}
