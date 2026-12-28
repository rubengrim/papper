// Integration tests with multiple logging threads

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "helpers/test_helpers.h"
#include "papper/filter.h"
#include "papper/papper.h"

using namespace papper_test;
using papper::LogLevel;

namespace
{

constexpr papper::Tag tag_odd{ "odd" };

// Starts n threads running fn(thread_index) and joins them
template <typename Fn>
void run_threads(int n, Fn fn)
{
    std::vector<std::thread> threads;
    for (int i = 0; i < n; i++)
    {
        threads.emplace_back([&fn, i] { fn(i); });
    }
    for (auto& t : threads)
    {
        t.join();
    }
}

// Parses "<thread> <seq>..." messages and checks that every thread's
// sequence numbers arrived exactly once and in order. Returns the number of
// messages per thread
std::map<int, int> check_per_thread_order(const std::vector<std::string>& msgs)
{
    std::map<int, int> next_seq;
    for (const std::string& msg : msgs)
    {
        int thread = -1, seq = -1;
        REQUIRE(std::sscanf(msg.c_str(), "%d %d", &thread, &seq) == 2);
        REQUIRE_MESSAGE(seq == next_seq[thread],
                        "thread " << thread << " expected seq "
                                  << next_seq[thread] << " got " << seq);
        next_seq[thread]++;
    }
    return next_seq;
}

// Payload of a deterministic but varying length for message `seq`
std::string payload(int thread, int seq)
{
    return std::string(static_cast<size_t>((seq * 7 + thread * 13) % 300),
                       static_cast<char>('a' + (seq + thread) % 26));
}

} // namespace

TEST_SUITE("Threads")
{

    TEST_CASE("many threads logging concurrently")
    {
        auto sink = make_only_sink();

        constexpr int n_threads = 8;
        constexpr int n_messages = 20000;

        run_threads(n_threads, [](int t) {
            papper::set_thread_name("worker_" + std::to_string(t));
            for (int i = 0; i < n_messages; i++)
            {
                PAPPER_INFO_B("{} {}", t, i);
            }
            sync_backend();
        });

        const auto events = sink->events();
        REQUIRE(events.size() == n_threads * n_messages);

        std::vector<std::string> messages;
        for (const auto& e : events)
        {
            messages.push_back(e.message);

            // Each event carries the name of the thread that logged it
            int t = -1;
            REQUIRE(std::sscanf(e.message.c_str(), "%d", &t) == 1);
            REQUIRE(e.thread_name == "worker_" + std::to_string(t));
        }

        const auto counts = check_per_thread_order(messages);
        REQUIRE(counts.size() == n_threads);
        for (const auto& [t, count] : counts)
        {
            CHECK(count == n_messages);
        }
    }

    TEST_CASE("blocking logs with small queues and varying message sizes")
    {
        auto sink = make_only_sink();

        constexpr int n_threads = 4;
        constexpr int n_messages = 20000;

        // Queues barely larger than the largest message, so writes block and
        // wrap around the queue constantly
        run_threads(n_threads, [](int t) {
            papper::init_thread(1024);
            for (int i = 0; i < n_messages; i++)
            {
                PAPPER_INFO_B("{} {} {}", t, i, payload(t, i));
            }
            sync_backend();
        });

        const auto messages = sink->messages();
        REQUIRE(messages.size() == n_threads * n_messages);
        check_per_thread_order(messages);

        for (const std::string& msg : messages)
        {
            int t = -1, i = -1;
            REQUIRE(std::sscanf(msg.c_str(), "%d %d", &t, &i) == 2);
            const std::string expected = std::to_string(t) + " "
                                         + std::to_string(i) + " "
                                         + payload(t, i);
            REQUIRE(msg == expected);
        }
    }

    TEST_CASE("blocking logs wait for a stalled backend instead of dropping")
    {
        auto sink = make_only_sink();

        constexpr int n_threads = 3;
        constexpr int n_messages = 2000;
        std::atomic<int> done = 0;
        std::vector<std::thread> threads;

        {
            BackendStaller staller;

            for (int t = 0; t < n_threads; t++)
            {
                threads.emplace_back([t, &done] {
                    // Each queue holds far fewer than n_messages events
                    papper::init_thread(1024);
                    for (int i = 0; i < n_messages; i++)
                    {
                        PAPPER_INFO_B("{} {}", t, i);
                    }
                    done++;
                    sync_backend();
                });
            }

            // While the backend is stalled the threads can't finish
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            CHECK(done.load() == 0);
            CHECK(sink->size() == 0);
        }

        for (auto& t : threads)
        {
            t.join();
        }

        CHECK(done.load() == n_threads);
        const auto messages = sink->messages();
        REQUIRE(messages.size() == n_threads * n_messages);
        check_per_thread_order(messages);
    }

    TEST_CASE("non-blocking logs are dropped when the queue is full")
    {
        auto sink = make_only_sink();

        constexpr int n_messages = 2000;
        std::atomic<bool> logged = false;
        std::thread logger;

        {
            BackendStaller staller;
            logger = std::thread([&] {
                papper::init_thread(1024);
                for (int i = 0; i < n_messages; i++)
                {
                    PAPPER_INFO("{}", i);
                }
                logged.store(true);
                sync_backend();
            });

            // Non-blocking logging never waits, even with a stalled backend
            CHECK(wait_until([&] { return logged.load(); }));
        }
        logger.join();

        // Exactly the events that fit before the queue filled up arrive, in
        // order
        const auto messages = sink->messages();
        CHECK(messages.size() > 0);
        CHECK(messages.size() < n_messages);
        for (size_t i = 0; i < messages.size(); i++)
        {
            REQUIRE(messages[i] == std::to_string(i));
        }
    }

    TEST_CASE("non-blocking logs under contention never corrupt events")
    {
        auto sink = make_only_sink();

        constexpr int n_threads = 4;
        constexpr int n_messages = 20000;

        run_threads(n_threads, [](int t) {
            papper::init_thread(2048);
            for (int i = 0; i < n_messages; i++)
            {
                PAPPER_INFO("{} {} {}", t, i, payload(t, i));
            }
            sync_backend();
        });

        // Some events may have been dropped, but every received one must be
        // intact and per thread sequence numbers must be increasing
        std::map<int, int> last_seq;
        const auto messages = sink->messages();
        CHECK(messages.size() <= n_threads * n_messages);
        for (const std::string& msg : messages)
        {
            int t = -1, i = -1;
            REQUIRE(std::sscanf(msg.c_str(), "%d %d", &t, &i) == 2);
            REQUIRE(msg
                    == std::to_string(t) + " " + std::to_string(i) + " "
                           + payload(t, i));
            if (last_seq.contains(t))
            {
                REQUIRE(i > last_seq[t]);
            }
            last_seq[t] = i;
        }
    }

    TEST_CASE("short lived threads")
    {
        auto sink = make_only_sink();

        constexpr int n_batches = 20;
        constexpr int threads_per_batch = 10;
        constexpr int n_messages = 20;

        // Threads exit without syncing, so the backend has to drain and clean
        // up the queues of dead threads
        for (int batch = 0; batch < n_batches; batch++)
        {
            run_threads(threads_per_batch, [batch](int t) {
                const int id = batch * threads_per_batch + t;
                for (int i = 0; i < n_messages; i++)
                {
                    PAPPER_INFO_B("{} {}", id, i);
                }
            });
        }

        constexpr size_t expected = n_batches * threads_per_batch * n_messages;
        CHECK(wait_until([&] { return sink->size() >= expected; },
                         std::chrono::seconds(30)));

        // Logging still works afterwards
        PAPPER_INFO("done");
        sync_backend();

        auto messages = sink->messages();
        REQUIRE(messages.size() == expected + 1);
        CHECK(messages.back() == "done");
        messages.pop_back();

        const auto counts = check_per_thread_order(messages);
        CHECK(counts.size() == n_batches * threads_per_batch);
        for (const auto& [t, count] : counts)
        {
            CHECK(count == n_messages);
        }
    }

    TEST_CASE("concurrent run_on_backend calls are serialized")
    {
        constexpr int n_threads = 8;
        constexpr int n_calls = 1000;

        // Not atomic: only ever touched on the backend thread
        static long counter = 0;
        counter = 0;

        run_threads(n_threads, [](int) {
            for (int i = 0; i < n_calls; i++)
            {
                papper::run_on_backend([](void*, void*, void*) { counter++; },
                                       nullptr,
                                       nullptr,
                                       nullptr);
            }
        });

        long result = 0;
        on_backend([&] { result = counter; });
        CHECK(result == n_threads * n_calls);
    }

    TEST_CASE("concurrent get_or_create_sink")
    {
        constexpr int n_threads = 8;

        SUBCASE("same name returns the same sink")
        {
            const std::string name = unique_name("shared");
            std::vector<std::shared_ptr<TestSink>> results(n_threads);

            run_threads(n_threads, [&](int t) {
                results[t] = papper::get_or_create_sink<TestSink>(name);
            });

            REQUIRE(results[0] != nullptr);
            for (const auto& sink : results)
            {
                CHECK(sink == results[0]);
            }
        }

        SUBCASE("different names get unique ids")
        {
            std::vector<std::string> names;
            for (int t = 0; t < n_threads; t++)
            {
                names.push_back(unique_name("concurrent"));
            }
            std::vector<std::shared_ptr<TestSink>> results(n_threads);

            run_threads(n_threads, [&](int t) {
                results[t] = papper::get_or_create_sink<TestSink>(names[t]);
            });

            std::set<uint32_t> ids;
            for (const auto& sink : results)
            {
                REQUIRE(sink != nullptr);
                ids.insert(sink->get_id());
            }
            CHECK(ids.size() == n_threads);
        }
    }

    TEST_CASE("concurrent thread renames")
    {
        auto sink = make_only_sink();
        sink->set_formatter<"{thread}|{message}">();

        run_threads(8, [](int t) {
            for (int round = 0; round < 50; round++)
            {
                papper::set_thread_name("t" + std::to_string(t) + "_r"
                                        + std::to_string(round));
                PAPPER_INFO("{} {}", t, round);
            }
            sync_backend();
        });

        for (const std::string& line : sink->formatted())
        {
            int t = -1, round = -1;
            REQUIRE(std::sscanf(line.c_str(), "t%d_r%d|", &t, &round) == 2);
            CHECK(line
                  == "t" + std::to_string(t) + "_r" + std::to_string(round)
                         + "|" + std::to_string(t) + " "
                         + std::to_string(round));
        }
        CHECK(sink->size() == 8 * 50);
    }

    TEST_CASE("sinks are created and removed while other threads log")
    {
        auto main_sink = make_only_sink();

        constexpr int n_loggers = 4;
        constexpr int n_messages = 5000;
        std::vector<std::thread> loggers;
        for (int t = 0; t < n_loggers; t++)
        {
            loggers.emplace_back([t] {
                for (int i = 0; i < n_messages; i++)
                {
                    PAPPER_INFO_B("{} {}", t, i);
                }
                sync_backend();
            });
        }

        // Global configuration iterates over the sinks in the store
        std::thread configurer([] {
            for (int i = 0; i < 50; i++)
            {
                papper::set_min_level(LogLevel::Trace);
            }
        });

        run_threads(4, [](int) {
            const std::string name = unique_name("short_lived");
            for (int i = 0; i < 50; i++)
            {
                auto sink = papper::get_or_create_sink<TestSink>(name);
                papper::register_sink(sink);
                papper::remove_sink(std::move(sink));
            }
        });

        configurer.join();
        for (auto& t : loggers)
        {
            t.join();
        }

        // Sinks coming and going must not affect the one that stays
        const auto counts = check_per_thread_order(main_sink->messages());
        CHECK(counts.size() == n_loggers);
        CHECK(main_sink->size() == n_loggers * n_messages);
    }

    TEST_CASE("sink configuration changes while other threads log")
    {
        auto main_sink = make_only_sink();
        auto extra_sink = make_sink();

        constexpr int n_loggers = 4;
        std::atomic<bool> stop = false;
        std::vector<std::thread> loggers;

        for (int t = 0; t < n_loggers; t++)
        {
            loggers.emplace_back([t, &stop] {
                // Throttled and capped so the test sink doesn't grow huge
                int i = 0;
                while (!stop.load() && i < 200000)
                {
                    if (i % 64 == 0)
                    {
                        std::this_thread::sleep_for(
                            std::chrono::microseconds(50));
                    }
                    if (i % 2 == 0)
                    {
                        PAPPER_INFO("{} {}", t, i);
                    }
                    else
                    {
                        PAPPER_WARN_B(tag_odd, "{} {}", t, i);
                    }
                    i++;
                }
                sync_backend();
            });
        }

        // Reconfigure the sinks in every way possible while the loggers run
        std::thread configurer([&] {
            for (int round = 0; round < 200; round++)
            {
                switch (round % 8)
                {
                case 0:
                    main_sink->set_min_level(LogLevel::Warn);
                    break;
                case 1:
                    main_sink->set_min_level(LogLevel::Trace);
                    break;
                case 2:
                    main_sink->set_filter(papper::filter::any_of(tag_odd));
                    break;
                case 3:
                    main_sink->clear_filter();
                    break;
                case 4:
                    main_sink->set_formatter<"{level} {message}">();
                    break;
                case 5:
                    main_sink->set_formatter<"{message}">();
                    break;
                case 6:
                    papper::register_sink(extra_sink);
                    break;
                case 7:
                    papper::unregister_sink(extra_sink);
                    break;
                }
            }
        });

        configurer.join();
        stop.store(true);
        for (auto& t : loggers)
        {
            t.join();
        }

        // After the dust settles the final configuration applies
        main_sink->clear();
        extra_sink->clear();
        PAPPER_INFO("final");
        sync_backend();

        CHECK(main_sink->formatted() == std::vector<std::string>{ "final" });
        CHECK(extra_sink->size() == 0);
    }

    TEST_CASE("concurrent global configuration changes while threads log")
    {
        auto sink = make_only_sink();
        std::atomic<bool> stop = false;

        std::thread logger([&] {
            int i = 0;
            while (!stop.load() && i < 200000)
            {
                if (i % 64 == 0)
                {
                    std::this_thread::sleep_for(std::chrono::microseconds(50));
                }
                PAPPER_INFO("{}", i++);
            }
            sync_backend();
        });

        run_threads(4, [](int t) {
            for (int round = 0; round < 50; round++)
            {
                if (t % 2 == 0)
                {
                    papper::set_min_level(round % 2 == 0 ? LogLevel::Info
                                                         : LogLevel::Trace);
                    papper::set_formatter<"{message}">();
                }
                else
                {
                    papper::set_filter(papper::filter::accept_all());
                    papper::clear_filter();
                    papper::disable_colors();
                }
            }
        });

        stop.store(true);
        logger.join();

        papper::set_min_level(LogLevel::Trace);
        sink->clear();
        PAPPER_INFO("final");
        sync_backend();
        CHECK(sink->formatted() == std::vector<std::string>{ "final" });
    }

    TEST_CASE("threads with different sinks configurations see consistent "
              "filtering")
    {
        auto low = make_sink();
        auto high = make_sink();
        papper::set_sinks(low, high);
        high->set_min_level(LogLevel::Error);

        run_threads(4, [](int t) {
            for (int i = 0; i < 1000; i++)
            {
                if (i % 10 == 0)
                {
                    PAPPER_ERROR_B("{} {}", t, i);
                }
                else
                {
                    PAPPER_DEBUG_B("{} {}", t, i);
                }
            }
            sync_backend();
        });

        CHECK(low->size() == 4000);
        CHECK(high->size() == 400);
        for (const auto& e : high->events())
        {
            CHECK(e.level == LogLevel::Error);
        }
    }

} // TEST_SUITE("Threads")
