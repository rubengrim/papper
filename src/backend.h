#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <thread>
#include <unordered_map>
#include <vector>

#include "papper/codec.h"
#include "papper/console_sink.h"
#include "papper/detail/control_event.h"
#include "papper/detail/event.h"
#include "papper/detail/frontend.h"
#include "papper/detail/queue.h"
#include "papper/detail/sink_store.h"
#include "papper/detail/static_ref.h"
#include "papper/detail/time.h"
#include "papper/diagnostics.h"
#include "papper/field.h"
#include "papper/log_event.h"
#include "papper/sink.h"
#include "papper/tag.h"

#if defined(PAPPER_LINUX)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <pthread.h>
#include <sched.h>
#endif

namespace papper::detail
{

struct ThreadContextNode
{
    ThreadContext* context;
    ThreadContextNode* next{ nullptr };
};

class Backend
{
  public:
    static Backend& get_or_create_instance()
    {
        static Backend* instance = new Backend{};
        return *instance;
    }

    Backend(const Backend&) = delete;
    Backend(Backend&&) = delete;
    Backend& operator=(const Backend&) = delete;
    Backend& operator=(Backend&&) = delete;

    enum class State
    {
        NotStarted,
        Running,
        ShuttingDown,
        Shutdown,
    };

    State get_backend_state() const
    {
        return _state.load(std::memory_order_acquire);
    }

    void register_thread(ThreadContext* context)
    {
        if (is_shutdown_or_shutting_down())
        {
            return;
        }

        ThreadContextNode* node = new ThreadContextNode;
        node->context = context;
        node->next = _head.load(std::memory_order_relaxed);
        while (!_head.compare_exchange_weak(node->next,
                                            node,
                                            std::memory_order_release,
                                            std::memory_order_relaxed))
        {
        }
    }

    void shutdown()
    {
        if (get_backend_state() == State::Running)
        {
            set_backend_state(State::ShuttingDown);
            if (_backend_thread.joinable())
            {
                _backend_thread.join();
            }

            drain_pre_shutdown_events();

            for (auto& sink : _active_sinks)
            {
                sink->flush();
            }

            set_backend_state(State::Shutdown);
        }
    }

    bool is_shutdown_or_shutting_down() const
    {
        State state = get_backend_state();
        return state == State::Shutdown || state == State::ShuttingDown;
    }

  private:
    bool try_pin_thread(int cpu_id)
    {
        // Thread pinning is not a thing on mac, so this function only does
        // something on linux (even openBSD and other non-linux unix platforms
        // don't support pinning I think)
        // Windows has pinning but is not supported by papper yet
#if defined(PAPPER_LINUX)
        if (cpu_id < 0 || cpu_id >= CPU_SETSIZE)
        {
            return false;
        }

        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(cpu_id, &cpuset);

        return pthread_setaffinity_np(
                   pthread_self(), sizeof(cpu_set_t), &cpuset)
               == 0;
#else
        diagnostics::report(papper::diagnostics::DiagnosticLevel::Warning,
                            "Failed to set CPU affinity for backend thread "
                            "because the CPU does not support it");
        (void)cpu_id;
        return false;
#endif
    }

    void set_backend_state(State state)
    {
        _state.store(state, std::memory_order_release);
    }

    size_t get_num_registered_threads() const
    {
        size_t count = 0;
        ThreadContextNode* node = _head.load(std::memory_order_acquire);
        while (node->next != nullptr)
        {
            count++;
            node = node->next;
        }

        return count;
    }

    void remove_and_delete_node(ThreadContextNode* node)
    {
        if (node == nullptr)
            return;

        // If node is head, set head to node->next and delete node
        ThreadContextNode* expected = node;
        // On failure, expected is loaded with acquire so that the nodes other
        // threads pushed in the meantime (and their next pointers) are
        // visible to the traversal below
        if (_head.compare_exchange_strong(expected,
                                          node->next,
                                          std::memory_order_acq_rel,
                                          std::memory_order_acquire))
        {
            delete node->context;
            delete node;

            return;
        }

        ThreadContextNode* current = expected;
        ThreadContextNode* previous = nullptr;
        while (current != nullptr && current != node)
        {
            previous = current;
            current = current->next;
        }

        if (current == nullptr)
        {
            return; // node was not found in list
        }

        previous->next = current->next;

        delete node->context;
        delete node;
    }

    void try_run_callback_event(const CallbackEventData& event) noexcept
    {
        if (event.cb == nullptr)
        {
            diagnostics::report(papper::diagnostics::DiagnosticLevel::Error,
                                "Control event callback function was nullptr");
            return;
        }

        try
        {
            event.cb(event.arg1, event.arg2, event.arg3);
        }
        catch (const std::exception& e)
        {
            diagnostics::report(papper::diagnostics::DiagnosticLevel::Error,
                                "An exception was caught during a control "
                                "event callback function run: %s",
                                e.what());
        }
        catch (...)
        {
            diagnostics::report(
                papper::diagnostics::DiagnosticLevel::Error,
                "An unknown exception was caught during a control "
                "event callback function run");
        }
    }

    bool sink_is_active(const Sink& sink) const
    {
        for (const auto& s : _active_sinks)
        {
            // Sinks are compared by pointer and not by id, since a sink that
            // replaces a removed one with the same name also has the same id
            if (s.get() == &sink)
            {
                return true;
            }
        }

        return false;
    }

    void set_sinks(const std::vector<std::shared_ptr<Sink>>& sinks)
    {
        const std::vector<std::shared_ptr<Sink>> previous_sinks
            = std::move(_active_sinks);
        _active_sinks.clear();

        for (const auto& sink : sinks)
        {
            register_sink(sink);
        }

        // Flush any sinks that may have been deactiveated from this
        // set_sinks() call
        for (const auto& sink : previous_sinks)
        {
            if (!sink_is_active(*sink))
            {
                sink->flush();
            }
        }
    }

    void register_sink(std::shared_ptr<Sink> sink)
    {
        if (!sink_is_active(*sink))
        {
            _active_sinks.push_back(sink);
        }
    }

    void unregister_sink(std::shared_ptr<Sink> sink)
    {
        for (size_t i = 0; i < _active_sinks.size(); i++)
        {
            if (_active_sinks[i] == sink)
            {
                // See set_sinks() for why this is needed
                _active_sinks[i]->flush();
                _active_sinks.erase(_active_sinks.begin() + i);
                return;
            }
        }
    }

    void read_and_process_control_event(const std::byte* buffer,
                                        ThreadContext* context)
    {
        ControlEventType type;
        Codec<ControlEventType>::decode(buffer, type);

        ControlEvent event;
        Codec<ControlEvent>::decode(buffer, event);

        std::atomic<ThreadControlEventStatus>* ctrl_event_status;
        Codec<StaticDataRef<std::atomic<ThreadControlEventStatus>>>::decode(
            buffer, ctrl_event_status);

        // Try to set the state to Processing via a CAS, which will let the
        // producer know that the backend has claimed responsibility for memory
        // cleanup.
        // If the producer has set the state to Abandoned before this point
        // (for instance if the backend has entered shutdown), the CAS will
        // fail here and the backend should not touch any event memory because
        // the producer might have freed it
        ThreadControlEventStatus expected = ThreadControlEventStatus::InQueue;
        if (!ctrl_event_status->compare_exchange_strong(
                expected,
                ThreadControlEventStatus::Processing,
                std::memory_order_acq_rel,
                std::memory_order_acquire))
        {
            return;
        }

        bool succeeded = true;
        switch (type)
        {
        case ControlEventType::Flush: {
            flush_all_sinks();
            break;
        }
        case ControlEventType::SetSinks: {
            set_sinks(*event.sink.sinks);
            break;
        }
        case ControlEventType::RegisterSink: {
            register_sink(event.sink.sinks->front());
            break;
        }
        case ControlEventType::UnregisterSink: {
            unregister_sink(event.sink.sinks->front());
            break;
        }
        case ControlEventType::SetTagExclusivity: {
            _exclusive_tags[event.tag_exclusivity.tag_id]
                = *event.tag_exclusivity.sink_ids;
            break;
        }
        case ControlEventType::ClearTagExclusivity: {
            _exclusive_tags.erase(event.tag_exclusivity.tag_id);
            break;
        }
        case ControlEventType::SetThreadName: {
            context->set_name(std::string_view{
                event.set_thread_name.name, event.set_thread_name.name_size });
            break;
        }
        case ControlEventType::CPUAffinity: {
            succeeded = try_pin_thread(event.cpu_affinity.cpu_id);
            break;
        }
        case ControlEventType::SleepDuration: {
            _sleep_duration = event.sleep_duration.duration;
            break;
        }
        case ControlEventType::FlushInterval: {
            _flush_interval
                = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    event.flush_interval.interval);
            break;
        }
        case ControlEventType::ClockResyncInterval: {
            _clock_resync_interval
                = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    event.clock_resync.interval);
            break;
        }
        case ControlEventType::Callback: {
            try_run_callback_event(event.callback_event);
            break;
        }
        }

        if (succeeded)
        {
            ctrl_event_status->store(
                ThreadControlEventStatus::FinishedSuccessfully,
                std::memory_order_release);
        }
        else
        {
            ctrl_event_status->store(
                ThreadControlEventStatus::FinishedUnsuccessfully,
                std::memory_order_release);
        }
    }

    // Reads and processes one single event from a buffer.
    // Returns the number of bytes that were read
    size_t read_and_process_single_event(const std::byte* buffer,
                                         ThreadContext* context)
    {
        EventHeader header;
        Codec<EventHeader>::decode(buffer, header);

        // nullptr means the event is a control event
        if (header.static_data == nullptr) [[unlikely]]
        {
            read_and_process_control_event(buffer, context);
            return control_event_encoded_size;
        }

        const size_t total_event_size
            = sizeof(EventHeader) + header.payload_size;

        _log_message_formatting_buffer.clear();
        _named_field_formatting_buffer.clear();
        std::span<NamedField> named_fields;
        header.static_data->decoding_fn(_log_message_formatting_buffer,
                                        _named_field_formatting_buffer,
                                        named_fields,
                                        buffer);

        LogEventData event_data = {
            .level = header.static_data->level,
            .tags = header.static_data->tags,
            .thread_name = context->get_name(),
            .timepoint = _clock.raw_timestamp_to_wall_time(header.timestamp),
            .filename = header.static_data->location.file_name(),
            .function_name = header.static_data->location.function_name(),
            .linenumber = header.static_data->location.line(),
            .named_fields = named_fields,
            .message = _log_message_formatting_buffer,
        };

        // Collect the ids of the allowed sinks for this event given the
        // exclusiveness of each tag
        //
        // Note that this creates the union of what each tag wants, so if an
        // event has two tags which are exclusive to different sinks, the event
        // will be sent to both sinks
        _allowed_sink_ids.clear();
        bool has_exclusive_tag = false;
        if (!_exclusive_tags.empty())
        {
            const std::span<const TagId> tag_ids = event_data.tags.get_ids();
            for (const TagId& id : tag_ids)
            {
                auto it = _exclusive_tags.find(id);
                if (it != _exclusive_tags.end())
                {
                    _allowed_sink_ids.insert(_allowed_sink_ids.end(),
                                             it->second.begin(),
                                             it->second.end());
                    has_exclusive_tag = true;
                }
            }
        }

        // Write the event to every active sink
        for (auto& sink : _active_sinks)
        {
            if (!has_exclusive_tag
                || std::ranges::find(_allowed_sink_ids, sink->get_id())
                       != _allowed_sink_ids.end())
            {
                sink->try_write(event_data);
            }
        }

        return total_event_size;
    }

    // Poll all threads for events, processes them, and returns true if there
    // were any events
    bool poll_threads()
    {

        ThreadContextNode* node = _head.load(std::memory_order_acquire);
        while (node != nullptr)
        {
            Queue& q = node->context->get_queue();
            QueueCopyBuffer& q_copy = node->context->get_queue_copy_buffer();

            // Copy the contents of the queues into backend local queues
            Queue::MultipleEventReadReservation read
                = q.reserve_read_many_continuous();
            if (read.buffer != nullptr)
            {
                // Make a copy of the events in the queue and commit the read
                // immediately
                std::memcpy(q_copy.buffer, read.buffer, read.size);
                q.commit_multiple_event_read(read.new_read_pos);

                q_copy.bytes_contained = read.size;
                q_copy.read_pos = 0;
            }
            else
            {
                q_copy.bytes_contained = 0;
                q_copy.read_pos = 0;
            }

            node = node->next;
        }

        bool processed_events = false;

        // Read from the queue copies round-robin until they are all empty
        bool processed_events_this_iter;
        do
        {
            processed_events_this_iter = false;
            node = _head.load(std::memory_order_acquire);

            while (node != nullptr)
            {
                ThreadContextNode* next = node->next;

                QueueCopyBuffer& q_copy
                    = node->context->get_queue_copy_buffer();

                // If there is more to read, read and process a single event
                // from the queue copy
                if (q_copy.read_pos < q_copy.bytes_contained)
                {
                    const size_t event_size = read_and_process_single_event(
                        &q_copy.buffer[q_copy.read_pos], node->context);
                    q_copy.read_pos += event_size;

                    processed_events_this_iter = true;
                    processed_events = true;
                }
                else if (!node->context->thread_is_alive()
                         && node->context->get_queue().is_empty())
                {
                    // Delete and remove the node+context from the
                    // list if the thread has been killed and there
                    // are no events left in the queue to process
                    remove_and_delete_node(node);
                }

                node = next;
            }
        } while (processed_events_this_iter);

        return processed_events;
    }

    // Drains every event that was send up to when shutdown was called
    void drain_pre_shutdown_events()
    {
        ThreadContextNode* node = _head.load(std::memory_order_acquire);
        while (node != nullptr)
        {
            Queue& q = node->context->get_queue();
            QueueCopyBuffer& q_copy = node->context->get_queue_copy_buffer();
            q_copy.bytes_contained = 0;
            q_copy.read_pos = 0;

            // Copy all events out of the queue
            // Since the events could be discontinous in memory (i.e. the first
            // part is stored at the end of the queue and the second part
            // wrapped and is stored at the front), this needs to happen in two
            // reads
            // The events will be placed continously in q_copy no matter their
            // placement in the queue
            Queue::MultipleEventReadReservation read
                = q.reserve_read_many_continuous();
            if (read.buffer != nullptr)
            {
                std::memcpy(q_copy.buffer, read.buffer, read.size);
                q.commit_multiple_event_read(read.new_read_pos);
                q_copy.bytes_contained = read.size;

                // If the first read succeeded, try reading again in case the
                // events lie discontinuously in memory
                read = q.reserve_read_many_continuous();
                if (read.buffer != nullptr)
                {
                    std::memcpy(&q_copy.buffer[q_copy.bytes_contained],
                                read.buffer,
                                read.size);
                    q.commit_multiple_event_read(read.new_read_pos);
                    q_copy.bytes_contained += read.size;
                }
            }

            node = node->next;
        }

        // Read from the queue copies round-robin until they are all empty
        bool processed_events_this_iter = false;
        do
        {
            processed_events_this_iter = false;
            node = _head.load(std::memory_order_acquire);

            while (node != nullptr)
            {
                QueueCopyBuffer& q_copy
                    = node->context->get_queue_copy_buffer();

                // If there is more to read, read and process a single event
                // from the queue copy
                if (q_copy.read_pos < q_copy.bytes_contained)
                {
                    const size_t event_size = read_and_process_single_event(
                        &q_copy.buffer[q_copy.read_pos], node->context);
                    q_copy.read_pos += event_size;

                    processed_events_this_iter = true;
                }

                // No node/thread context removal happens here because the
                // process will exit soon anyway and free the memory

                node = node->next;
            }
        } while (processed_events_this_iter);
    }

    void flush_all_sinks() const
    {
        for (auto& s : _active_sinks)
        {
            s->flush();
        }
    }

    Backend()
    {
        if (!_clock.init())
        {
            diagnostics::report(
                papper::diagnostics::DiagnosticLevel::Error,
                "CPU does not have an invariant time stamp counter, so papper "
                "can not run. The backend worker thread will not be started.");
            return;
        }

        set_backend_state(State::Running);

        _backend_thread = std::thread([this]() {
            // Create and set the default sink
            auto default_sink
                = SinkStore::get_or_create_instance()
                      .get_or_create_sink<ConsoleSink>("papper_default_sink");
            _active_sinks = { default_sink };

            uint64_t last_clock_resync = 0;
            uint64_t last_flush = 0;

            uint64_t now = read_tsc();
            while (get_backend_state() == State::Running)
            {
                // Check if the clock should be resynced
                now = read_tsc();
                if (_clock.to_int_ns(now - last_clock_resync)
                    > _clock_resync_interval.count())
                {
                    last_clock_resync = now;
                    _clock.sync_to_system_clock();
                    _clock.recalculate_utc_offset();
                }

                poll_threads();

                // Check if the sinks should be flushed
                now = read_tsc();
                if (_clock.to_int_ns(now - last_flush)
                    > _flush_interval.count())
                {
                    last_flush = now;
                    flush_all_sinks();
                }

                std::this_thread::sleep_for(_sleep_duration);
            }
        });

        std::atexit([]() { get_or_create_instance().shutdown(); });
    }

  private:
    std::atomic<State> _state = State::NotStarted;
    std::atomic<ThreadContextNode*> _head = nullptr;
    Clock _clock;

    std::chrono::nanoseconds _flush_interval = std::chrono::seconds{ 2 };
    std::chrono::nanoseconds _clock_resync_interval
        = std::chrono::milliseconds{ 200 };
    std::chrono::nanoseconds _sleep_duration
        = std::chrono::microseconds{ 100 };

    std::vector<std::shared_ptr<Sink>> _active_sinks;
    std::unordered_map<TagId, std::vector<SinkId>> _exclusive_tags;
    // Only used while processing an event, but kept to reuse its memory
    std::vector<SinkId> _allowed_sink_ids;

    std::string _log_message_formatting_buffer;
    std::string _named_field_formatting_buffer;

    std::thread _backend_thread;
};

}
