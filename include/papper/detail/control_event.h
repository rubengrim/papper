#pragma once

#include <atomic>
#include <bitset>
#include <chrono>
#include <cstddef>

#include "papper/codec.h"
#include "papper/detail/event.h"
#include "papper/tag.h"

namespace papper::detail
{
// Control events are sent through the thread queues like normal log events,
// then the backend reads them and performs a change to the logger config based
// on the event For example, a Sink control event tells the backend to
// change to a new sink
enum class ControlEventType
{
    Flush,
    SetSinks,
    RegisterSink,
    UnregisterSink,
    SetTagExclusivity,
    ClearTagExclusivity,
    SetThreadName,
    CPUAffinity,
    FlushInterval,
    SleepDuration,
    ClockResyncInterval,
    Callback,
};

// Used for diagnostic messages
inline const char* control_event_type_to_string(const ControlEventType type)
{
    switch (type)
    {
    case ControlEventType::Flush:
        return "Flush";
    case ControlEventType::SetSinks:
        return "SetSinks";
    case ControlEventType::RegisterSink:
        return "RegisterSink";
    case ControlEventType::UnregisterSink:
        return "UnregisterSink";
    case ControlEventType::SetTagExclusivity:
        return "SetTagExclusivity";
    case ControlEventType::ClearTagExclusivity:
        return "ClearTagExclusivity";
    case ControlEventType::SetThreadName:
        return "SetThreadName";
    case ControlEventType::CPUAffinity:
        return "CPUAffinity";
    case ControlEventType::FlushInterval:
        return "FlushInterval";
    case ControlEventType::SleepDuration:
        return "SleepDuration";
    case ControlEventType::ClockResyncInterval:
        return "ClockResyncInterval";
    case ControlEventType::Callback:
        return "Callback";
    }

    return "Unknown";
}

// State of the control event shared between caller and the backend
// Each logging thread context holds one single atomic ThreadControlEventStatus
//
// The backend sets the state to Processing when it has recieved the event,
// which also means it is now responsible for any memory freeup. If the state
// is never set to Processing (backend shuts down), it is the caller's
// responsibility to free memory instead
//
// If the backend shuts down while the caller waits for the event to be
// processed, the caller will attempt to set the state to Abandoned via a CAS,
// and if that succeeds the backend will not process the event. If the CAS
// fails the backend has already entered the shutdown drain loop, so the event
// will be processed.
//
// Most of this state behaviour is to handle ownership and which thread
// deletes memory, since control events often consist of pointers to dynamic
// memory
enum ThreadControlEventStatus
{
    NotQueued,
    InQueue,
    Processing,
    Abandoned,
    FinishedSuccessfully,
    FinishedUnsuccessfully,
};

// Result of push_control_event()
//
// NotProcessed means that the backend never processed the event, so freeup of
// any dynamic mamory sent in the event lies on the caller
//
// Succeeded means that the event was processed sucessfully and the backend
// owns the memory
//
// Failed means that the event was processed but that it failed, for instance
// if a CPUAffinity control event was processed but the cpu does not support
// setting cpu affinity. Backend is responsible for memory cleanup also here.
enum class ControlEventResult
{
    NotProcessed,
    Succeeded,
    Failed,
};

struct SinkEventData
{
    // A 1 at bit i of the mask means that the sink with id i is selected
    // Whether "selected" means that it should be registered, unregistered or
    // anything else is up to the event type
    const std::bitset<PAPPER_MAX_NUM_SINKS>* sink_id_mask;
};

struct TagExclusivityEventData
{
    TagId tag_id;
    // The tag is exclusive to all sinks selected in the mask
    const std::bitset<PAPPER_MAX_NUM_SINKS>* sink_id_mask;
};

struct SetThreadNameEventData
{
    const char* name;
    size_t name_size;
};

struct CPUAffinityEventData
{
    int cpu_id;
};

struct FlushIntervalEventData
{
    std::chrono::nanoseconds interval;
};

struct SleepDurationEventData
{
    std::chrono::nanoseconds duration;
};

struct ClockResyncIntervalEventData
{
    std::chrono::nanoseconds interval;
};

// Instructs the backend to call cb(arg1, arg2, arg3)
// The backend will always pass all three arguments to the function, but some
// can be nullptr if they are not used by the cb function
struct CallbackEventData
{
    void (*cb)(void*, void*, void*);
    void* arg1;
    void* arg2;
    void* arg3;
};

union ControlEvent
{
    SinkEventData sink;
    TagExclusivityEventData tag_exclusivity;
    SetThreadNameEventData set_thread_name;
    CPUAffinityEventData cpu_affinity;
    FlushIntervalEventData flush_interval;
    SleepDurationEventData sleep_duration;
    ClockResyncIntervalEventData clock_resync;
    CallbackEventData callback_event;
};

static_assert(std::is_trivially_copyable_v<ControlEvent>,
              "ControlEvent must be trivially copyable");

// Encoded size of a control event in the thread queue
inline constexpr size_t control_event_encoded_size
    = sizeof(EventHeader) + sizeof(ControlEventType) + sizeof(ControlEvent)
      + sizeof(std::atomic<ThreadControlEventStatus>*);

// Pushes a control event to the queue and blocks until the backend has handled
// it. Defined in frontend.cpp, since it uses the thread's queue
//
// See ThreadControlEventStatus for event state handling and ControlEventResult
// for who is responsible for freeing any dynamic memory sent in an event
ControlEventResult push_control_event(ControlEventType type,
                                      const ControlEvent& event);

}

namespace papper
{

// Enable the codec that encodes with a simple memcpy for the ControlEvent
// type, since all its members are trivially copyable
template <>
inline constexpr bool enable_simple_codec<detail::ControlEvent> = true;

}
