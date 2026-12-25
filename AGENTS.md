# AGENTS.md

papper is an asynchronous, header-only C++20 logging library focused on low
latency at the call site. Logging threads only copy their arguments into a
queue, and a single backend thread does all formatting and I/O.

## Git: never commit

**Do not commit or push any changes.** The maintainer reviews and commits
everything personally. Leave your changes in the working tree and summarize
what you changed. This applies even when a task is finished and all tests pass.

The working tree may contain the maintainer's own uncommitted work, so don't
stash, reset, restore or discard changes you didn't make.

## Commands

```sh
tests/run_tests.sh                    # Configure, build and run all tests
tests/run_tests.sh -R unit            # Extra args are forwarded to ctest
tests/run_tests.sh --sanitize thread  # TSan (or: --sanitize address)
benchmark/run_benchmarks.sh           # Compare against other log libraries
```

`tests/`, `example/` and `benchmark/` are standalone CMake projects. The
top-level `CMakeLists.txt` only defines the `papper::papper` interface target.

## Layout

The public API is in `include/papper/` (start with `papper.h`), and internals
are in `include/papper/detail/`. `todo.txt` is the maintainer's own notes.

## Architecture

```
logging thread                         backend thread
PAPPER_INFO(...)                       poll all thread queues
  -> encode args with Codec<T>           -> decode args and format message
  -> per-thread SPSC Queue     ------>   -> Sink::try_write (level + filter)
                                         -> Sink::write (PatternFormatter, I/O)
```

- **Frontend** (`detail/frontend.h`): each call site has `constexpr` static data
  with a pointer to a decoding function that knows the argument types. Events
  carry a pointer to that data, a timestamp and the encoded arguments.
- **Queue** (`detail/queue.h`): one lock-free SPSC ring buffer per thread. When
  it is full, the normal macros drop the event, while the `_B` variants block.
- **Codec** (`codec.h`): copies arguments into and out of the queue. User types
  need `enable_simple_codec<T>` (memcpy) or a `Codec` specialization.
- **Backend** (`detail/backend.h`): a singleton that processes the queues
  round-robin, so order is only guaranteed within a thread. Drains at exit.
- **Control events** (`detail/control_event.h`): runtime configuration goes
  through the same queues as log events, and blocks the caller until the backend
  has processed it. `run_on_backend()` is a helper to send a callback function pointer 
  through the queue for the backend to run
- **Sinks** (`sink.h`, `detail/sink_store.h`): `SinkStore` owns all sinks and the
  defaults for new ones. Creating a sink does not activate it. That takes
  `set_sinks()` or `register_sink()`.
- **Patterns** (`detail/pattern_formatter.h`): parsed at compile time, with errors reported
  through `static_assert`.
- **Named fields** (`detail/field.h`): used for structured logging. They must
  be passed after all format arguments in the log macro.

## Invariants to preserve

- **Keep the log call path cheap.**
- **Only the backend thread touches sink and backend state.** Change it from
  other threads through a control event or `run_on_backend()`, as the setters
  in `Sink` do.
- **Never push a control event from the backend thread.** It would wait for
  itself forever. This includes calling any configuration function from a
  sink's `write()`/`flush()`, a filter, or a `run_on_backend()` callback.
- **Handle `NotProcessed`.** If the backend has shut down, the caller still
  owns any memory passed in a control event. See `Sink::set_pattern()`.
- **`LogEventData` is only valid during `write()`.** Sinks that need the data
  later must copy it.
- **Report internal problems with `detail::diagnostics::report()`** instead of
  throwing or printing. It takes a printf-style format string.

Supported platforms are Linux, macOS and other Unixes on x86-64 and ARM64 (see `detail/platform.h`)

## Code style

- Format the code you change with `.clang-format`, but don't reformat whole
  files, since several existing files differ from what clang-format produces.
- Code must compile without warnings with both GCC and Clang.
- Comments explain why something is done, or a non-obvious constraint, but code should 
be self-explanatory as much as possible

## Testing

- Tests use doctest. Add or update tests along with any behavior change.
- List new unit test files in `papper-unit-tests` in `tests/CMakeLists.txt`,
  and add integration tests with `papper_integration_test(name)`. Each
  integration test is its own process, because the backend and sink store are
  process-wide singletons.
- In integration tests, use `make_only_sink()` for a capturing sink and
  `sync_backend()` to wait for the calling thread's events. Don't use sleeps
  for synchronization. `BackendStaller` stalls the backend, for example to fill
  a queue.
- Run with `--sanitize thread` after touching the queue, frontend, backend,
  control events or sink store, and `--sanitize address` after touching codecs
  or memory ownership.
