#include "backend.h"

namespace papper::detail
{

// Declared in frontend.h, which can't include the backend
void register_thread(ThreadContext* context)
{
    Backend::get_or_create_instance().register_thread(context);
}

bool backend_is_shutdown_or_shutting_down()
{
    return Backend::get_or_create_instance().is_shutdown_or_shutting_down();
}

}
