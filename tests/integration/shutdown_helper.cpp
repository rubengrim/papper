// Helper program for test_shutdown.cpp. Each mode exercises papper while the
// process exits, and the test inspects the output files afterwards.
//
// Usage:
//   papper-shutdown-helper drain <log file> <n threads> <n messages>
//     Logs from several threads and returns from main without waiting for the
//     backend. Every event must still end up in the log file.
//
//   papper-shutdown-helper after_shutdown <log file> <result file>
//     Uses papper from an atexit handler that runs after the backend has shut
//     down. Nothing may block or crash; the results are written to the result
//     file.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "papper/file_sink.h"
#include "papper/papper.h"

namespace
{

std::string result_path;

int drain(const char* log_path, int n_threads, int n_messages)
{
    auto sink = papper::get_or_create_sink<papper::FileSink>("file", log_path);
    if (sink == nullptr)
    {
        return 2;
    }
    sink->set_pattern<"{message}">();
    papper::set_sinks(sink);

    std::vector<std::thread> threads;
    for (int t = 0; t < n_threads; t++)
    {
        threads.emplace_back([t, n_messages] {
            for (int i = 0; i < n_messages; i++)
            {
                PAPPER_INFO_B("{} {}", t, i);
            }
        });
    }
    for (auto& t : threads)
    {
        t.join();
    }

    PAPPER_INFO("main done");
    // Return right away: the backend must drain everything at exit
    return 0;
}

// Runs after the backend's own atexit handler, since it's registered before
// the backend is started
void use_papper_after_shutdown()
{
    FILE* out = std::fopen(result_path.c_str(), "w");
    if (out == nullptr)
    {
        std::_Exit(3);
    }

    // The main thread's context is gone by now
    PAPPER_INFO("from main after shutdown");
    std::fprintf(out, "main_log_returned\n");

    // A new thread gets a fresh context, which the shut down backend will
    // never read from
    std::thread t([out] {
        papper::init_thread(1024);
        for (int i = 0; i < 1000; i++)
        {
            // Would block forever if blocking logs didn't check for shutdown
            PAPPER_INFO_B("blocking {}", i);
        }
        std::fprintf(out, "thread_blocking_log_returned\n");

        papper::set_thread_name("late");
        std::fprintf(out, "thread_set_name_returned\n");

        const auto result = papper::run_on_backend(
            [](void*, void*, void*) {}, nullptr, nullptr, nullptr);
        std::fprintf(out,
                     "thread_callback_result=%s\n",
                     result == papper::BackendCallbackResult::NotProcessed
                         ? "NotProcessed"
                         : "Processed");
    });
    t.join();

    std::fprintf(out, "done\n");
    std::fclose(out);
}

int after_shutdown(const char* log_path, const char* result_file)
{
    result_path = result_file;
    std::atexit(use_papper_after_shutdown);

    // Starts the backend, which registers its shutdown atexit handler
    auto sink = papper::get_or_create_sink<papper::FileSink>("file", log_path);
    if (sink == nullptr)
    {
        return 2;
    }
    sink->set_pattern<"{message}">();
    papper::set_sinks(sink);
    PAPPER_INFO("before exit");
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 5 && std::strcmp(argv[1], "drain") == 0)
    {
        return drain(argv[2], std::atoi(argv[3]), std::atoi(argv[4]));
    }
    if (argc == 4 && std::strcmp(argv[1], "after_shutdown") == 0)
    {
        return after_shutdown(argv[2], argv[3]);
    }

    std::fprintf(stderr, "invalid arguments\n");
    return 1;
}
