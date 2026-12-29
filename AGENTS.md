# AGENTS.md

papper is an asynchronous C++20 logging library focused on low latency at the
call site. Logging threads only copy their arguments into a
queue, and a single backend thread does all formatting and I/O.

## Git: never commit

Do not commit or push any changes. The maintainer reviews and commits
everything personally.

The working tree may contain the maintainer's own uncommitted work, so don't
stash, reset, restore or discard changes you didn't make.

## Commands

```sh
tests/run_tests.sh                    # Configure, build and run all tests
tests/run_tests.sh -R unit            # Extra args are forwarded to ctest
tests/run_tests.sh --sanitize thread  # TSan (or: --sanitize address)
benchmark/run_benchmarks.sh           # Build and run benchmarks
```

`tests/`, `example/` and `benchmark/` are standalone CMake projects. The
top-level `CMakeLists.txt` defines the `papper::papper` library target.

## Layout

The public API is in `include/papper/` (`papper.h` contains the core api), and internals
are in `include/papper/detail/`. `src/` has the compiled `.cpp` files and private
headers.

Templates and `constexpr` code should lie in headers inside `ìnclude/papper/`, while
other code can be declared in `include/papper/` and defined in the corresponding 
.cpp file in `src/`. `backend.h` is the only header that doesn't lie in `ìnclude/papper/` 
since it is never to be included by users.

## Architecture

- Frontend (`detail/frontend.h`): each call site has `constexpr` static data
  with a pointer to a decoding function that knows the argument types. Events
  carry a pointer to that data, a timestamp and the encoded arguments.
- Queue (`detail/queue.h`): one lock-free SPSC ring buffer per thread. When
  it is full, the normal macros drop the event, while the `_B` variants block.
- Codec (`codec.h`): copies arguments into and out of the queue. User types
  need `enable_simple_codec<T>` (memcpy) or a `Codec` specialization.
- Backend (`src/backend.h`): a singleton that processes the queues
  round-robin, so order is only guaranteed within a thread. Drains at exit.
- Control events (`detail/control_event.h`): runtime configuration goes
  through the same queues as log events, and blocks the caller until the backend
  has processed it. `run_on_backend()` is a helper to send a callback function pointer 
  through the queue for the backend to run
- Sinks (`sink.h`, `detail/sink_store.h`): `SinkStore` owns all sinks and the
  defaults for new ones. Creating a sink does not activate it. That takes
  `set_sinks()` or `register_sink()`. `remove_sink()` deactivates a sink and
  removes it from the store. Available sinks are ConsoleSink and FileSink.
- Formatters (`detail/formatter.h`): Every sink has a formatter which formats 
  log events to text. There are currently two available formatters: PatternFormatter 
  which writes log events according to a pattern string (parsed at compile time), and
  JsonFormatter which formats to json. Users can create their own by deriving from 
  papper::Formatter.
- Named fields (`detail/field.h`): used for structured logging. They must
  be passed after all format arguments in the log macro.

## Things to keep in mind

- Keep the log call path cheap.
- Only the backend thread touches sink and backend state. Other threads configure state
  via control events. (`run_on_backend()` can be used here)
- Never push a control event from the backend thread. It would wait for
  itself forever. This includes calling any configuration function from a
  sink's `write()`/`flush()`, a filter, or a `run_on_backend()` callback.
- Be careful with memory sent through control events. A check for ControlEventResult
  can be used to see if the backend thread has taken ownership of any memory of if the
  caller must free it.
- `LogEventData` is only valid during `write()`. Sinks that need the data
  later must deep copy its data.
- papper should be exception free, report errors with `detail::diagnostics::report()`.
  Also catch any exceptions from std or other dependencies and report them in the same way. 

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
- IMPORTANT: Generally after a code change, it is fine to only run tests in the
  basic configuration, i.e. with clang (or gcc if clang is not available) and without 
  a sanitizer. Only run with `--sanitize thread` after touching the queue, frontend, backend,
  control events or sink store, and `--sanitize address` after touching codecs
  or memory ownership. Avoid running tests in parallell because that heats up my computer.
