#pragma once

namespace papper::detail
{

enum class ControlEventResult;

}

namespace papper
{

using BackendCallbackResult = detail::ControlEventResult;

// Utility for sending a callback control event
BackendCallbackResult run_on_backend(void (*cb)(void*, void*, void*),
                                     void* arg1, void* arg2, void* arg3);

}
