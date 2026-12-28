#include "papper/diagnostics.h"

#include <cstdarg>
#include <cstdio>

namespace papper::detail::diagnostics
{

void default_diagnostic_handler(papper::diagnostics::DiagnosticLevel lvl,
                                const char* msg) noexcept
{
    std::fprintf(stderr,
                 "[papper %s] %s\n",
                 lvl == papper::diagnostics::DiagnosticLevel::Warning
                     ? "warning"
                     : "error",
                 msg);
}

std::atomic<papper::diagnostics::DiagnosticHandler> diagnostic_handler
    = default_diagnostic_handler;

void report(papper::diagnostics::DiagnosticLevel level, const char* fmt_str,
            ...) noexcept
{
#ifndef PAPPER_DISABLE_DIAGNOSTICS
    char message[512];
    va_list args;
    va_start(args, fmt_str);
    std::vsnprintf(message, sizeof(message), fmt_str, args);
    va_end(args);

    if (auto h = diagnostic_handler.load(std::memory_order_acquire))
        h(level, message);
#else
    (void)level;
    (void)fmt_str;
#endif
}

}
