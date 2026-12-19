#pragma once

#include "papper/detail/control_event.h"
#include "papper/detail/frontend.h"

namespace papper
{

using BackendCallbackResult = detail::ControlEventResult;

// Utility for sending a callback control event
inline BackendCallbackResult run_on_backend(void (*cb)(void*, void*, void*),
                                            void* arg1, void* arg2, void* arg3)
{
    detail::ControlEvent event;
    event.callback_event = detail::CallbackEventData{
        .cb = cb,
        .arg1 = arg1,
        .arg2 = arg2,
        .arg3 = arg3,
    };

    return detail::push_control_event(detail::ControlEventType::Callback,
                                      event);
}

}
