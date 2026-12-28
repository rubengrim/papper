#include "papper/detail/frontend.h"

#include "papper/detail/control_event.h"
#include "papper/detail/queue.h"
#include "papper/diagnostics.h"

namespace papper::detail
{

size_t clamp_queue_capacity(const size_t capacity)
{
    if (capacity < control_event_encoded_size)
    {
        diagnostics::report(
            papper::diagnostics::DiagnosticLevel::Warning,
            "Attempted to set thread queue capacity to %zu bytes which is "
            "too small. The capacity was clamped to %zu bytes which is "
            "papper's minimum.",
            capacity,
            control_event_encoded_size);
        return control_event_encoded_size;
    }

    return capacity;
}

ThreadContextHandler::ThreadContextHandler(const size_t queue_size)
{
    _context = new ThreadContext{ queue_size };
    register_thread(_context);
}

ThreadContext* ThreadContextHandler::create_context(const size_t queue_size)
{
    // Init the handler as thread_local so its destructor runs when the
    // frontend thread dies
    static thread_local ThreadContextHandler handler{ queue_size };
    return _context;
}

void init_thread_context(const size_t queue_size)
{
    ThreadContext* context = ThreadContextHandler::get_context();
    if (context == nullptr)
    {
        ThreadContextHandler::create_context(queue_size);
    }
    else
    {
        diagnostics::report(papper::diagnostics::DiagnosticLevel::Warning,
                            "Attempted to initialize thread context after it "
                            "has already been initialized.");
    }
}

ControlEventResult push_control_event(const ControlEventType type,
                                      const ControlEvent& event)
{
    // Get the thread context, create it if it hasn't been initialized, and
    // drop the message if it's been marked dead
    ThreadContext* context = ThreadContextHandler::get_context();
    if (context == nullptr) [[unlikely]]
    {
        context = ThreadContextHandler::create_context();
    }
    else if (reinterpret_cast<std::uintptr_t>(context)
             == ThreadContextHandler::_dead_context_marker) [[unlikely]]
    {
        return ControlEventResult::NotProcessed;
    }

    Queue& q = context->get_queue();

    const size_t write_size = control_event_encoded_size;

    std::byte* buffer = nullptr;
    Queue::SingleEventWriteReservation write
        = Queue::SingleEventWriteReservation{};
    // Block if the queue is full and retry until we have our write block
    while (buffer == nullptr)
    {
        if (write_size > q.get_capacity())
        {
            diagnostics::report(
                papper::diagnostics::DiagnosticLevel::Warning,
                "Dropped a control event of type "
                "ControlEventType::%s because its encoded size "
                "(%zu bytes) is larger than the thread queue "
                "capacity (%zu bytes), so it would block forever.",
                control_event_type_to_string(type),
                write_size,
                q.get_capacity());
            return ControlEventResult::NotProcessed;
        }

        write = q.reserve_write(write_size);
        buffer = write.buffer;

        // Check if backend is shut down or we'll spin forever
        if (backend_is_shutdown_or_shutting_down()) [[unlikely]]
        {
            return ControlEventResult::NotProcessed;
        }
    }

    // Static data being nullptr signals that this is not a log event
    Codec<void*>::encode(buffer, nullptr, sizeof(void*));
    Codec<uint64_t>::encode(buffer, 0, sizeof(uint64_t));
    Codec<size_t>::encode(buffer, 0, sizeof(size_t));

    Codec<ControlEventType>::encode(buffer, type, sizeof(ControlEventType));
    Codec<ControlEvent>::encode(buffer, event, sizeof(ControlEvent));

    std::atomic<ThreadControlEventStatus>* status
        = context->get_ctrl_event_status();
    status->store(ThreadControlEventStatus::InQueue,
                  std::memory_order_release);
    Codec<StaticDataRef<std::atomic<ThreadControlEventStatus>>>::encode(
        buffer, StaticDataRef(status), sizeof(void*));

    q.commit_write(write.new_write_pos);

    // Block until the backend has processed the event
    ThreadControlEventStatus current;
    while (true)
    {
        current = status->load(std::memory_order_acquire);
        if (current == ThreadControlEventStatus::FinishedSuccessfully
            || current == ThreadControlEventStatus::FinishedUnsuccessfully)
        {
            break;
        }

        // If the backend shuts down while we wait for the event to be
        // processed, attempt to set the state to Abandoned via a CAS,
        // and if that succeeds the backend will not process the event. If the
        // CAS fails the backend has already entered the shutdown drain loop,
        // so the event will be processed
        if (current == ThreadControlEventStatus::InQueue
            && backend_is_shutdown_or_shutting_down()) [[unlikely]]
        {
            ThreadControlEventStatus expected
                = ThreadControlEventStatus::InQueue;
            if (status->compare_exchange_strong(
                    expected,
                    ThreadControlEventStatus::Abandoned,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire))
            {
                return ControlEventResult::NotProcessed;
            }
        }
    }

    status->store(ThreadControlEventStatus::NotQueued,
                  std::memory_order_release);

    return current == ThreadControlEventStatus::FinishedSuccessfully
               ? ControlEventResult::Succeeded
               : ControlEventResult::Failed;
}

}
