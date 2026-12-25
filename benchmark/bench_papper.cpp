#include <cstdio>
#include <cstdlib>

#include "bench.h"
#include "papper/file_sink.h"
#include "papper/papper.h"

namespace
{

bench::Options options;
bench::Clock::time_point throughput_start;

// papper has no flush call, its backend only finishes writing all queued
// messages and flushes its sinks in its own atexit handler. This is
// registered with atexit before the backend is created, so it runs after the
// backend's handler, i.e. once everything has been written.
void finish()
{
    if (options.mode == bench::Mode::Throughput)
        bench::report_throughput(options, throughput_start);
    bench::check_log_file(options);
}

} // namespace

int main(int argc, char** argv)
{
    options = bench::parse_args(argc, argv, "papper");

    // Must happen before anything creates the backend, see finish()
    std::atexit(finish);

    // papper drops messages when a queue is full, so for throughput make the
    // queues big enough to hold every message (~70 bytes each)
    if (options.mode == bench::Mode::Throughput)
        papper::set_default_queue_size((size_t)options.messages
                                       / options.threads * 128);
    else if (options.mode == bench::Mode::Latency)
        papper::set_default_queue_size(512 * 1024);

    auto sink = papper::get_or_create_sink<papper::FileSink>(
        "bench", options.log_file, true);
    if (sink == nullptr)
    {
        // papper already reported why the file couldn't be opened. Skip
        // finish(), nothing was logged
        std::_Exit(1);
    }
    sink->set_formatter<
        "[{time:HMSus}] ({level}) ({file}:{line}) {message}">();
    sink->set_flush_buffer_size(64 * 1024);
    papper::set_sinks(sink);

    if (options.backend_cpu >= 0
        && !papper::pin_backend_thread(options.backend_cpu))
    {
        std::fprintf(stderr,
                     "Failed to pin backend thread to cpu %d\n",
                     options.backend_cpu);
        // Skip finish(), nothing was logged
        std::_Exit(1);
    }

    auto init_thread = [] {
        papper::init_thread();
        papper::set_thread_name("bench");
    };
    auto log = [](int i, double d, const std::string& s) {
        PAPPER_INFO("Logging int: {}, double: {:.3f}, string: {}", i, d, s);
    };

    if (options.mode == bench::Mode::Latency)
        bench::run_latency(options, init_thread, log);
    else
        throughput_start = bench::run_throughput(options, init_thread, log);

    // Results are reported by finish() once the backend has shut down
}
