#pragma once

#include <atomic>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>

#include <fmt/compile.h>
#include <fmt/format.h>
#include <utility>

#include "papper/codec.h"
#include "papper/detail/control_event.h"
#include "papper/detail/diagnostics.h"
#include "papper/detail/event.h"
#include "papper/detail/queue.h"
#include "papper/detail/static_ref.h"
#include "papper/detail/time.h"
#include "papper/field.h"
#include "papper/tag.h"

/* Thread context/queue handling, log macro implementation and argument
 * decoding */

namespace papper::detail
{

template <typename T>
inline constexpr bool is_named_field_v = false;
template <typename T>
inline constexpr bool is_named_field_v<NamedFieldArg<T>> = true;

// Whether no regular format argument comes after a named field argument
template <typename... Args>
consteval bool named_fields_come_last()
{
    [[maybe_unused]] bool found_field = false;
    bool in_order = true;
    ((is_named_field_v<Args> ? void(found_field = true)
                             : void(in_order = in_order && !found_field)),
     ...);
    return in_order;
}

// Whether a decoded field value has to be formatted into a string, because
// NamedField's variant can't hold it directly
template <typename T>
inline constexpr bool is_formatted_field_value_v
    = !std::is_arithmetic_v<T> && !std::is_same_v<T, std::string_view>;

template <typename T>
void convert_to_named_field(const DecodedNamedFieldArg<T>& arg,
                            NamedField* fields, const size_t field_idx,
                            std::string& named_field_format_buffer,
                            size_t* format_buffer_start_idxs,
                            size_t* format_buffer_lengths)
{
    fields[field_idx].name = arg.name;

    if constexpr (is_formatted_field_value_v<T>)
    {
        // Format the field value into the buffer, and save the start index and
        // length of the field, so a string_view can be created from it later
        const size_t field_start_idx = named_field_format_buffer.size();
        fmt::format_to(std::back_inserter(named_field_format_buffer),
                       FMT_COMPILE("{}"),
                       arg.value);
        const size_t field_length
            = named_field_format_buffer.size() - field_start_idx;
        format_buffer_start_idxs[field_idx] = field_start_idx;
        format_buffer_lengths[field_idx] = field_length;
    }
    // char must be checked before the integral types, since it is one itself
    else if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, char>)
    {
        fields[field_idx].value = arg.value;
    }
    else if constexpr (std::floating_point<T>)
    {
        fields[field_idx].value = arg.value;
    }
    else if constexpr (std::signed_integral<T>)
    {
        fields[field_idx].value = (int64_t)arg.value;
    }
    else if constexpr (std::unsigned_integral<T>)
    {
        fields[field_idx].value = (uint64_t)arg.value;
    }
    else
    {
        static_assert(std::is_same_v<T, std::string_view>);
        fields[field_idx].value = arg.value;
    }
}

// Formats log arguments into the output buffer
template <typename CompiledFmtStr, typename... Args>
auto decode_and_format(std::string& formatted_message,
                       std::string& named_field_format_buffer,
                       std::span<NamedField>& named_fields,
                       const std::byte*& args_data)
{
    constexpr size_t n_args = sizeof...(Args);
    // Count the number of field args, i.e. of type NamedFieldArg<T>
    constexpr size_t n_field_args
        = (0 + ... + (is_named_field_v<Args> ? 1 : 0));
    constexpr size_t n_format_args = n_args - n_field_args;

    constexpr bool fields_come_last = named_fields_come_last<Args...>();
    static_assert(fields_come_last,
                  "A regular format argument was passed after a named "
                  "field argument (papper::field()). Any named field "
                  "arguments must come last when calling the log macro.");

    // Decode arguments into tuple
    std::tuple<typename Codec<Args>::DecodedT...> args;
    std::apply(
        [&](auto&... arg) { (Codec<Args>::decode(args_data, arg), ...); },
        args);

    // If the order is wrong the static_assert above has already failed. The
    // rest is skipped so the compiler doesn't bury that message in other
    // errors
    if constexpr (fields_come_last)
    {
        [&formatted_message, &args]<size_t... I>(std::index_sequence<I...>) {
            return fmt::format_to(std::back_inserter(formatted_message),
                                  CompiledFmtStr{},
                                  std::get<I>(args)...);
        }(std::make_index_sequence<n_format_args>());
    }

    if constexpr (fields_come_last && n_field_args > 0)
    {
        // Named fields that need to be formatted to strings are formatted
        // directly into named_field_format_buffer one after another. Since
        // that buffer may be reallocated as more fields are placed into it, we
        // can't build string_views pointing into the buffer directly. Instead
        // we save the start index and length of each field and build the
        // actual string_views in a second pass once all fields have been
        // formatted
        size_t format_buffer_start_idxs[n_field_args] = { 0 };
        size_t format_buffer_lengths[n_field_args] = { 0 };

        static NamedField fields[n_field_args];
        size_t field_idx = 0;

        // Convert every field arg into a NamedField and store in fields
        //
        // Some fields will be formatted to string here
        [&]<size_t... Is>(std::index_sequence<Is...>) {
            (convert_to_named_field(std::get<n_format_args + Is>(args),
                                    fields,
                                    field_idx++,
                                    named_field_format_buffer,
                                    format_buffer_start_idxs,
                                    format_buffer_lengths),
             ...);
        }(std::make_index_sequence<n_field_args>());

        // Build a string_view pointing into named_field_format_buffer for
        // every named field that was formatted into a string
        [&]<size_t... Is>(std::index_sequence<Is...>) {
            (
                [&] {
                    using Arg = std::tuple_element_t<n_format_args + Is,
                                                     decltype(args)>;
                    if constexpr (is_formatted_field_value_v<
                                      decltype(Arg::value)>)
                    {
                        fields[Is].value = std::string_view{
                            named_field_format_buffer.data()
                                + format_buffer_start_idxs[Is],
                            format_buffer_lengths[Is]
                        };
                    }
                }(),
                ...);
        }(std::make_index_sequence<n_field_args>());

        // fields is static so this span is valid until the next call to
        // decode_and_format with the same template params
        named_fields = std::span{ fields, n_field_args };
    }
    else
    {
        named_fields = {};
    }
}

// Called when initializing the thread queues
// A queue must at the very least be able to hold a single control
// event
inline size_t clamp_queue_capacity(const size_t capacity)
{
    if (capacity < control_event_encoded_size)
    {
        diagnostics::report(
            DiagnosticLevel::Warning,
            "Attempted to set thread queue capacity to %zu bytes which is "
            "too small. The capacity was clamped to %zu bytes which is "
            "papper's minimum.",
            capacity,
            control_event_encoded_size);
        return control_event_encoded_size;
    }

    return capacity;
}

// Small wrapper around a byte array, how many bytes it contains, and how much
// has been read from it
//
// Stored in the ThreadContext so the backend can copy the frontend queue and
// read from this instead
struct QueueCopyBuffer
{
    QueueCopyBuffer(const size_t capacity)
    {
        buffer = new std::byte[capacity];
        memset(buffer, 0, capacity);
    }

    ~QueueCopyBuffer()
    {
        delete[] buffer;
    }

    QueueCopyBuffer(QueueCopyBuffer&) = delete;
    QueueCopyBuffer& operator=(QueueCopyBuffer&) = delete;

    // One or more events from the queue are copied into the copy buffer each
    // poll iteration
    std::byte* buffer;
    // Contains the total size of all events currently in the copy buffer
    size_t bytes_contained = 0;
    size_t read_pos = 0;
};

class ThreadContext
{
  public:
    ThreadContext(const size_t queue_size)
        : _is_alive{ true }, _q{ clamp_queue_capacity(queue_size) },
          _copy_buffer{ _q.get_physical_capacity() }
    {
        static std::atomic<size_t> thread_counter = 0;
        _id = ++thread_counter;
        _name = "thread_" + std::to_string(_id);
    }

    Queue& get_queue()
    {
        return _q;
    }

    QueueCopyBuffer& get_queue_copy_buffer()
    {
        return _copy_buffer;
    }

    size_t get_id() const
    {
        return _id;
    }

    std::string_view get_name() const
    {
        return _name;
    }

    void set_name(std::string_view name)
    {
        _name = name;
    }

    bool thread_is_alive() const
    {
        return _is_alive.load(std::memory_order_acquire);
    }

    std::atomic<ThreadControlEventStatus>* get_ctrl_event_status()
    {
        return &_ctrl_event_status;
    }

    void kill()
    {
        _is_alive.store(false, std::memory_order_release);
    }

  private:
    size_t _id;
    std::string _name;
    std::atomic<bool> _is_alive;
    std::atomic<ThreadControlEventStatus> _ctrl_event_status
        = ThreadControlEventStatus::NotQueued;
    Queue _q;
    QueueCopyBuffer _copy_buffer;
};

inline void register_thread(ThreadContext* context);
inline bool backend_is_shutdown_or_shutting_down();

class ThreadContextHandler
{
  public:
    ~ThreadContextHandler()
    {
        // Don't delete the context here, just mark it as dead and
        // let the background thread delete it when all remaining queue events
        // have been read
        _context->kill();
        // Set it to a dummy marker so the frontend knows not to
        // send any more messages through it
        _context = reinterpret_cast<ThreadContext*>(
            ThreadContextHandler::_dead_context_marker);
    }

    static ThreadContext* create_context(const size_t queue_size
                                         = globals::default_queue_size)
    {
        // Init the handler as thread_local so its destructor runs when the
        // frontend thread dies
        static thread_local ThreadContextHandler handler{ queue_size };
        return _context;
    }

    static ThreadContext* get_context()
    {
        return _context;
    }

  private:
    ThreadContextHandler(const size_t queue_size)
    {
        _context = new ThreadContext{ queue_size };
        register_thread(_context);
    }

  public:
    static constexpr std::uintptr_t _dead_context_marker
        = alignof(ThreadContext);

  private:
    inline static thread_local constinit ThreadContext* _context = nullptr;
};

inline void init_thread_context(const size_t queue_size
                                = globals::default_queue_size)
{
    ThreadContext* context = ThreadContextHandler::get_context();
    if (context == nullptr)
    {
        ThreadContextHandler::create_context(queue_size);
    }
    else
    {
        diagnostics::report(DiagnosticLevel::Warning,
                            "Attempted to initialize thread context after it "
                            "has already been initialized.");
    }
}

// Pushes a control event to the queue and blocks until the backend has handled
// it
//
// See control_events.h for event state handling and who is responsible for
// freeing any dynamic memory sent in an event
inline ControlEventResult push_control_event(const ControlEventType type,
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
                DiagnosticLevel::Warning,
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
};

template <bool Block, typename... Args>
constexpr void push_log_event(const CallSiteStaticData* static_event_data,
                              Args&&... args)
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
        return;
    }

    Queue& q = context->get_queue();

    // To get rid of warnings, clamp size_store to length 1 when there are no
    // arguments
    constexpr size_t n_args_clamped
        = sizeof...(Args) >= 1 ? sizeof...(Args) : 1;
    size_t size_store[n_args_clamped];
    size_t size_store_idx = 0;

    auto push_to_store
        = [&size_store, &size_store_idx](size_t arg_size) -> size_t {
        size_store[size_store_idx++] = arg_size;
        return arg_size;
    };

    // Count the total encoded argument size, and save each argument's size in
    // size_store
    size_t total_args_size = 0;
    if constexpr (sizeof...(args) > 0)
    {
        total_args_size
            = (push_to_store(
                   Codec<std::remove_cvref_t<Args>>::encoded_size(args))
               + ...);
    }
    size_t header_plus_args_size = total_args_size + sizeof(EventHeader);

    // TODO: If the cpu doesn't have invariant tsc, we have to fall back to
    // chrono, so must figure out how to handle that
    const uint64_t timestamp = read_tsc();
    // const uint64_t timestamp = 0;

    Queue::SingleEventWriteReservation write
        = q.reserve_write(header_plus_args_size);
    std::byte* buffer = write.buffer;

    if constexpr (Block)
    {
        // Block until there is space in queue
        while (buffer == nullptr)
        {
            if (header_plus_args_size > q.get_capacity())
            {
                diagnostics::report(
                    DiagnosticLevel::Warning,
                    "Dropped a blocking message because its encoded "
                    "size (%zu bytes) is larger than the thread queue "
                    "capacity (%zu bytes), so it would block forever.",
                    header_plus_args_size,
                    q.get_capacity());
                return;
            }

            write = q.reserve_write(header_plus_args_size);
            buffer = write.buffer;

            // Check if backend is shut down or we'll spin forever
            if (backend_is_shutdown_or_shutting_down()) [[unlikely]]
            {
                return;
            }
        }
    }
    else
    {
        if (buffer == nullptr)
        {
            // TODO: Add diagnostic message here? Must have some kind of logic
            // for maximum output frequency in that case so we don't output
            // 1000 diagnostic messages for dropped events
            return; // Not enough queue space, drop the event
        }
    }

    Codec<StaticDataRef<const CallSiteStaticData>>::encode(
        buffer, StaticDataRef(static_event_data), sizeof(CallSiteStaticData*));
    Codec<uint64_t>::encode(buffer, timestamp, sizeof(uint64_t));
    Codec<size_t>::encode(buffer, total_args_size, sizeof(size_t));

    size_store_idx = 0;
    [[maybe_unused]] auto encode_arg
        = [&buffer, &size_store, &size_store_idx]<typename ArgT>(
              const ArgT& arg) {
              const size_t size = size_store[size_store_idx++];
              Codec<std::remove_cvref_t<ArgT>>::encode(buffer, arg, size);
          };
    (encode_arg(args), ...);

    q.commit_write(write.new_write_pos);
}

/* Utilities for the PAPPER_LOG_IMPL macro: */

// If the call has tags, the second argument is the format string, otherwise
// the first argument is the format string
template <bool FirstArgIsTags, typename FirstArgF, typename SecondArgF>
consteval std::string_view get_fmt_str(FirstArgF arg1, SecondArgF arg2)
{
    if constexpr (FirstArgIsTags)
    {
        return arg2();
    }
    else
    {
        return arg1();
    }
}

// If the call has tags, the first argument is the format string, so it should
// not be pushed as a format arg
template <bool FirstArgIsTags, bool Blocking, typename First, typename... Rest>
void resolve_args_and_push_event(const CallSiteStaticData& static_data,
                                 First&& first, Rest&&... rest)
{
    if constexpr (FirstArgIsTags)
    {
        push_log_event<Blocking>(&static_data, rest...);
    }
    else
    {
        push_log_event<Blocking>(&static_data, first, rest...);
    }
}

// Specialization for log calls with no tags and no format args, only a format
// string
template <bool FirstArgIsTags, bool Blocking>
void resolve_args_and_push_event(const CallSiteStaticData& static_data)
{
    push_log_event<Blocking>(&static_data);
}

template <typename CompiledFmtStr, typename... Args>
struct DecodingFunction
{
    static constexpr auto value = &decode_and_format<CompiledFmtStr, Args...>;
};

// This is only declared, and never called
//
// It is used together with decltype to get the correct DecodingFunction, which
// holds the actual function pointer
template <bool HasTags, typename CompileFmtStr, typename First,
          typename... Rest>
auto get_decoding_fn(CompileFmtStr, First&&, Rest&&...) -> std::conditional_t<
    HasTags, DecodingFunction<CompileFmtStr, std::remove_cvref_t<Rest>...>,
    DecodingFunction<CompileFmtStr, std::remove_cvref_t<First>,
                     std::remove_cvref_t<Rest>...>>;

// Specialization for log calls with no tags and no format args, only a format
// string
template <bool HasTags, typename CompileFmtStr>
auto get_decoding_fn(CompileFmtStr) -> DecodingFunction<CompileFmtStr>;

template <typename T>
constexpr bool is_tags_v = std::is_same_v<std::remove_cvref_t<T>, Tag>
                           || std::is_same_v<std::remove_cvref_t<T>, TagSet>;

template <bool ArgIsTags, typename ArgF>
consteval TagSet get_tag_set(ArgF arg)
{
    if constexpr (ArgIsTags)
    {
        return TagSet{ arg() };
    }
    else
    {
        // No tags, return empty set
        return TagSet{};
    }
}

} // end namespace papper::detail

#define PAPPER_GET_FIRST(first, ...) first

// Like FMT_COMPILE() but works for std::string_view
#define PAPPER_COMPILE_STRING(str)                                            \
    [] {                                                                      \
        struct PapperCompileString : fmt::compiled_string                     \
        {                                                                     \
            using char_type [[maybe_unused]] = char;                          \
            constexpr explicit operator fmt::string_view() const              \
            {                                                                 \
                return str;                                                   \
            }                                                                 \
        };                                                                    \
        return PapperCompileString{};                                         \
    }()

#define PAPPER_LOG_IMPL(blocking, level, tags_or_fmt_str, ...)                \
    do                                                                        \
    {                                                                         \
        static constexpr bool is_tags                                         \
            = papper::detail::is_tags_v<decltype(tags_or_fmt_str)>;           \
        static constexpr papper::TagSet tag_set                               \
            = papper::detail::get_tag_set<is_tags>(                           \
                [&]() -> decltype(auto) { return (tags_or_fmt_str); });       \
        static constexpr papper::detail::SizedTagSet<tag_set.n_tags()>        \
            sized_tag_set{ tag_set };                                         \
        static constexpr papper::TagSetView tag_set_view                      \
            = sized_tag_set.get_view();                                       \
        static constexpr std::string_view fmt_str                             \
            = papper::detail::get_fmt_str<is_tags>(                           \
                [&]() -> decltype(auto) { return (tags_or_fmt_str); },        \
                [&]() {                                                       \
                    return PAPPER_GET_FIRST(__VA_ARGS__ __VA_OPT__(, ) "");   \
                });                                                           \
        static constexpr auto compile_fmt_str                                 \
            = PAPPER_COMPILE_STRING(fmt_str);                                 \
        static constexpr papper::detail::CallSiteStaticData static_data = {   \
            level,                                                            \
            tag_set_view,                                                     \
            decltype(papper::detail::get_decoding_fn<is_tags>(                \
                compile_fmt_str __VA_OPT__(, ) __VA_ARGS__))::value,          \
            std::source_location::current(),                                  \
        };                                                                    \
        papper::detail::resolve_args_and_push_event<is_tags, blocking>(       \
            static_data __VA_OPT__(, ) __VA_ARGS__);                          \
    } while (0)
