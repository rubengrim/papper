// Integration tests for backend control: callbacks, thread names, CPU
// pinning, sleep duration, queue sizes and diagnostics

#include <doctest/doctest.h>

#include <atomic>
#include <bit>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "helpers/test_helpers.h"
#include "papper/papper.h"
#include "papper/util.h"

using namespace papper_test;
using papper::BackendCallbackResult;
using papper::diagnostics::DiagnosticLevel;

using Strings = std::vector<std::string>;

namespace
{

// Capacity of the calling thread's queue, or 0 if it has none
size_t current_queue_capacity()
{
    papper::detail::ThreadContext* context
        = papper::detail::ThreadContextHandler::get_context();
    if (context == nullptr)
    {
        return 0;
    }
    return context->get_queue().get_capacity();
}

// Runs fn on a new thread and waits for it
template <typename Fn>
void run_in_thread(Fn fn)
{
    std::thread t{ fn };
    t.join();
}

} // namespace

TEST_SUITE("Backend")
{

    TEST_CASE("run_on_backend runs the callback on the backend thread")
    {
        struct Args
        {
            std::thread::id backend_thread;
            int a = 0;
            int b = 0;
            int c = 0;
        };

        Args args;
        int two = 2, three = 3;
        const BackendCallbackResult result = papper::run_on_backend(
            [](void* a1, void* a2, void* a3) {
                auto* out = static_cast<Args*>(a1);
                out->backend_thread = std::this_thread::get_id();
                out->a = 1;
                out->b = *static_cast<int*>(a2);
                out->c = *static_cast<int*>(a3);
            },
            &args,
            &two,
            &three);

        CHECK(result == BackendCallbackResult::Succeeded);
        // run_on_backend blocks until the callback has run
        CHECK(args.a == 1);
        CHECK(args.b == 2);
        CHECK(args.c == 3);
        CHECK(args.backend_thread != std::this_thread::get_id());
        CHECK(args.backend_thread != std::thread::id{});

        // Always the same backend thread
        std::thread::id again;
        on_backend([&] { again = std::this_thread::get_id(); });
        CHECK(again == args.backend_thread);
    }

    TEST_CASE("run_on_backend is ordered with the thread's log events")
    {
        auto sink = make_only_sink();

        PAPPER_INFO("before");
        size_t seen = 0;
        on_backend([&] { seen = sink->size(); });
        PAPPER_INFO("after");
        sync_backend();

        CHECK(seen == 1);
        CHECK(sink->size() == 2);
    }

    TEST_CASE("exceptions thrown by callbacks are caught and reported")
    {
        DiagnosticCapture diagnostics;

        SUBCASE("std::exception")
        {
            on_backend([] { throw std::runtime_error("callback failure"); });
            CHECK(diagnostics.count(DiagnosticLevel::Error) == 1);
            CHECK(diagnostics.contains("callback failure"));
        }

        SUBCASE("unknown exception")
        {
            on_backend([] { throw 42; });
            CHECK(diagnostics.count(DiagnosticLevel::Error) == 1);
            CHECK(diagnostics.contains("unknown exception"));
        }

        // The backend keeps running
        auto sink = make_only_sink();
        PAPPER_INFO("still alive");
        sync_backend();
        CHECK(sink->size() == 1);
    }

    TEST_CASE("a nullptr callback is reported and does not crash")
    {
        DiagnosticCapture diagnostics;
        const BackendCallbackResult result
            = papper::run_on_backend(nullptr, nullptr, nullptr, nullptr);
        CHECK(result != BackendCallbackResult::NotProcessed);
        CHECK(diagnostics.count(DiagnosticLevel::Error) == 1);
    }

    TEST_CASE("set_thread_name")
    {
        auto sink = make_only_sink();

        run_in_thread([] {
            PAPPER_INFO("default name");
            {
                // The name is copied, so its lifetime doesn't matter
                std::string name = "renamed_thread";
                papper::set_thread_name(name);
                name = "garbage";
            }
            PAPPER_INFO("new name");
            papper::set_thread_name("second_name");
            PAPPER_INFO("second name");
            sync_backend();
        });

        const auto events = sink->events();
        REQUIRE(events.size() == 3);
        CHECK(
            std::string_view{ events[0].thread_name }.starts_with("thread_"));
        // Renaming only affects events logged after it
        CHECK(events[1].thread_name == "renamed_thread");
        CHECK(events[2].thread_name == "second_name");
    }

    TEST_CASE("thread names are per thread")
    {
        auto sink = make_only_sink();
        sink->set_formatter<"{thread}:{message}">();

        papper::set_thread_name("main_thread");
        run_in_thread([] {
            papper::set_thread_name("other_thread");
            PAPPER_INFO("from other");
            sync_backend();
        });
        PAPPER_INFO("from main");
        sync_backend();

        CHECK(
            sink->formatted()
            == Strings{ "other_thread:from other", "main_thread:from main" });
    }

    TEST_CASE("each thread gets a unique default name")
    {
        auto sink = make_only_sink();

        for (int i = 0; i < 3; i++)
        {
            run_in_thread([] {
                PAPPER_INFO("x");
                sync_backend();
            });
        }

        const auto events = sink->events();
        REQUIRE(events.size() == 3);
        CHECK(events[0].thread_name != events[1].thread_name);
        CHECK(events[1].thread_name != events[2].thread_name);
        CHECK(events[0].thread_name != events[2].thread_name);
    }

    TEST_CASE("pin_backend_thread")
    {
        DiagnosticCapture diagnostics;

#if defined(__linux__)
        CHECK(papper::pin_backend_thread(0));
        CHECK_FALSE(papper::pin_backend_thread(-1));
        CHECK_FALSE(papper::pin_backend_thread(1 << 20));
#else
        // Pinning is only supported on Linux
        CHECK_FALSE(papper::pin_backend_thread(0));
        CHECK(diagnostics.count(DiagnosticLevel::Warning) == 1);
#endif

        // The backend keeps working after a pin attempt
        auto sink = make_only_sink();
        PAPPER_INFO("after pinning");
        sync_backend();
        CHECK(sink->size() == 1);
    }

    TEST_CASE("set_backend_sleep_duration")
    {
        auto sink = make_only_sink();

        SUBCASE("zero sleep")
        {
            papper::set_backend_sleep_duration(std::chrono::microseconds(0));
            for (int i = 0; i < 100; i++)
            {
                PAPPER_INFO("{}", i);
            }
            sync_backend();
            CHECK(sink->size() == 100);
        }

        SUBCASE("long sleep delays processing")
        {
            papper::set_backend_sleep_duration(std::chrono::milliseconds(200));
            // Wait out a sleep that started before the change took effect
            sync_backend();

            const auto start = std::chrono::steady_clock::now();
            PAPPER_INFO("x");
            sync_backend();
            const auto elapsed = std::chrono::steady_clock::now() - start;

            CHECK(sink->size() == 1);
            // The event is picked up at the next wakeup, at most one sleep
            // away
            CHECK(elapsed < std::chrono::seconds(2));
        }

        papper::set_backend_sleep_duration(std::chrono::microseconds(100));
    }

    TEST_CASE("init_thread sets the queue size")
    {
        run_in_thread([] {
            CHECK(current_queue_capacity() == 0);
            papper::init_thread(5000);
            CHECK(current_queue_capacity() == std::bit_ceil(5000u));
        });

        run_in_thread([] {
            papper::init_thread(1 << 16);
            CHECK(current_queue_capacity() == (1 << 16));
        });
    }

    TEST_CASE("init_thread after the thread is already initialized warns")
    {
        DiagnosticCapture diagnostics;

        run_in_thread([] {
            papper::init_thread(4096);
            papper::init_thread(8192);
            CHECK(current_queue_capacity() == 4096);
        });
        CHECK(diagnostics.count(DiagnosticLevel::Warning) == 1);

        diagnostics.clear();
        run_in_thread([] {
            // Logging initializes the thread with the default queue size
            PAPPER_INFO("implicit init");
            papper::init_thread(4096);
            CHECK(current_queue_capacity()
                  == std::bit_ceil(
                      papper::detail::globals::default_queue_size.load()));
        });
        CHECK(diagnostics.count(DiagnosticLevel::Warning) == 1);
    }

    TEST_CASE("a too small queue size is clamped")
    {
        DiagnosticCapture diagnostics;
        auto sink = make_only_sink();

        run_in_thread([] {
            papper::init_thread(1);
            CHECK(
                current_queue_capacity()
                == std::bit_ceil(papper::detail::control_event_encoded_size));

            // Small events and control events still work
            PAPPER_INFO("tiny queue");
            papper::set_thread_name("tiny");
            sync_backend();
        });

        CHECK(diagnostics.count(DiagnosticLevel::Warning) == 1);
        const auto events = sink->events();
        REQUIRE(events.size() == 1);
        CHECK(events[0].message == "tiny queue");
    }

    TEST_CASE("set_default_queue_size affects threads created afterwards")
    {
        const size_t original
            = papper::detail::globals::default_queue_size.load();

        papper::set_default_queue_size(3000);
        run_in_thread([] {
            PAPPER_INFO("x");
            CHECK(current_queue_capacity() == 4096);
        });
        run_in_thread([] {
            // init_thread without a size also uses the default
            papper::init_thread();
            CHECK(current_queue_capacity() == 4096);
        });
        run_in_thread([] {
            // An explicit size overrides the default
            papper::init_thread(1 << 15);
            CHECK(current_queue_capacity() == (1 << 15));
        });

        papper::set_default_queue_size(original);
        run_in_thread([&] {
            PAPPER_INFO("x");
            CHECK(current_queue_capacity() == std::bit_ceil(original));
        });
    }

    TEST_CASE("events larger than the queue are dropped")
    {
        auto sink = make_only_sink();
        DiagnosticCapture diagnostics;

        run_in_thread([] {
            papper::init_thread(1024);
            const std::string too_big(2000, 'x');

            // Non-blocking: silently dropped
            PAPPER_INFO("{}", too_big);
            // Blocking: dropped with a warning instead of blocking forever
            PAPPER_INFO_B("{}", too_big);
            // Events that fit still go through
            PAPPER_INFO("fits");
            sync_backend();
        });

        CHECK(sink->messages() == Strings{ "fits" });
        CHECK(diagnostics.count(DiagnosticLevel::Warning) == 1);
    }

    TEST_CASE("set_diagnostic_handler installs a custom handler")
    {
        static std::atomic<int> calls = 0;
        calls = 0;

        papper::diagnostics::set_diagnostic_handler(
            [](DiagnosticLevel, const char*) noexcept { calls++; });
        papper::register_sink(nullptr);
        CHECK(calls == 1);

        papper::diagnostics::set_diagnostic_handler(nullptr);
        papper::register_sink(nullptr);
        CHECK(calls == 1);

        papper::diagnostics::set_diagnostic_handler(
            &papper::detail::diagnostics::default_diagnostic_handler);
    }

    TEST_CASE("events from exited threads are still delivered")
    {
        auto sink = make_only_sink();

        // The thread exits without waiting for the backend
        run_in_thread([] {
            for (int i = 0; i < 100; i++)
            {
                PAPPER_INFO("{}", i);
            }
        });

        CHECK(wait_until([&] { return sink->size() == 100; }));
        const auto messages = sink->messages();
        REQUIRE(messages.size() == 100);
        for (int i = 0; i < 100; i++)
        {
            CHECK(messages[i] == std::to_string(i));
        }
    }

} // TEST_SUITE("Backend")
