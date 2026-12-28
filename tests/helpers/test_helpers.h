#pragma once

// Helpers shared by the integration tests

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>
#include <vector>

#include "papper/papper.h"
#include "papper/util.h"

// Print vectors of strings in failed assertions
namespace doctest
{
template <>
struct StringMaker<std::vector<std::string>>
{
    static String convert(const std::vector<std::string>& v)
    {
        std::string out = "{";
        for (size_t i = 0; i < v.size(); i++)
        {
            out += (i == 0 ? "\"" : ", \"") + v[i] + "\"";
        }
        out += "}";
        return String{ out.c_str() };
    }
};
} // namespace doctest

namespace papper_test
{

// Copy of everything a sink receives about an event
struct CapturedEvent
{
    papper::LogLevel level;
    // TagSetViews always live in static storage at the call site, so keeping a
    // pointer is safe
    const papper::TagSetView* tags;
    std::string thread_name;
    papper::TimePoint timepoint;
    std::string filename;
    std::string function_name;
    uint32_t line;
    std::string message;
    // The event formatted by the sink's formatter, without the newline that
    // every formatted event ends with
    std::string formatted;
};

// Sink that records every event it receives. write() and flush() are called
// on the backend thread, so all access is guarded by a mutex
class TestSink final : public papper::Sink
{
  public:
    explicit TestSink(bool colors_supported = false)
        : _colors_supported{ colors_supported }
    {
    }

    void write(const papper::LogEventData& event) override
    {
        std::string formatted;
        format_log_event_to(
            formatted, event, _colors_enabled && _colors_supported);
        // doctest assertions can't be used here on the backend thread, so make
        // later comparisons fail if the newline is missing
        if (formatted.ends_with('\n'))
        {
            formatted.pop_back();
        }
        else
        {
            formatted += "<missing newline>";
        }

        std::lock_guard lock{ _mutex };
        _events.push_back(CapturedEvent{
            .level = event.level,
            .tags = &event.tags,
            .thread_name = std::string{ event.thread_name },
            .timepoint = event.timepoint,
            .filename = std::string{ event.filename },
            .function_name = std::string{ event.function_name },
            .line = event.linenumber,
            .message = std::string{ event.message },
            .formatted = std::move(formatted),
        });
    }

    void flush() override
    {
        _flush_count.fetch_add(1, std::memory_order_relaxed);
    }

    bool supports_colors() const override
    {
        return _colors_supported;
    }

    std::vector<CapturedEvent> events() const
    {
        std::lock_guard lock{ _mutex };
        return _events;
    }

    std::vector<std::string> messages() const
    {
        std::lock_guard lock{ _mutex };
        std::vector<std::string> result;
        for (const auto& e : _events)
        {
            result.push_back(e.message);
        }
        return result;
    }

    std::vector<std::string> formatted() const
    {
        std::lock_guard lock{ _mutex };
        std::vector<std::string> result;
        for (const auto& e : _events)
        {
            result.push_back(e.formatted);
        }
        return result;
    }

    size_t size() const
    {
        std::lock_guard lock{ _mutex };
        return _events.size();
    }

    void clear()
    {
        std::lock_guard lock{ _mutex };
        _events.clear();
    }

    size_t flush_count() const
    {
        return _flush_count.load(std::memory_order_relaxed);
    }

  private:
    const bool _colors_supported;
    mutable std::mutex _mutex;
    std::vector<CapturedEvent> _events;
    std::atomic<size_t> _flush_count = 0;
};

// Returns a name that is unique within the process
inline std::string unique_name(std::string_view prefix = "sink")
{
    static std::atomic<int> counter = 0;
    return std::string{ prefix } + "_" + std::to_string(counter++);
}

inline std::shared_ptr<TestSink> make_sink(bool colors_supported = false)
{
    auto sink = papper::get_or_create_sink<TestSink>(unique_name("test_sink"),
                                                     colors_supported);
    REQUIRE(sink != nullptr);
    return sink;
}

// Creates a new test sink and makes it the only active sink
inline std::shared_ptr<TestSink> make_only_sink(bool colors_supported = false)
{
    auto sink = make_sink(colors_supported);
    papper::set_sinks(sink);
    return sink;
}

// Blocks until the backend has processed every event the calling thread has
// sent before this call. Events from one thread are always processed in
// order, so a round trip through the queue works as a barrier
inline papper::BackendCallbackResult sync_backend()
{
    return papper::run_on_backend(
        [](void*, void*, void*) {}, nullptr, nullptr, nullptr);
}

// Runs fn on the backend thread and blocks until it has finished
inline papper::BackendCallbackResult on_backend(std::function<void()> fn)
{
    return papper::run_on_backend(
        [](void* f, void*, void*) {
            (*static_cast<std::function<void()>*>(f))();
        },
        &fn,
        nullptr,
        nullptr);
}

// Polls the predicate until it returns true or the timeout passes
template <typename Pred>
bool wait_until(Pred pred,
                std::chrono::milliseconds timeout = std::chrono::seconds(10))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!pred())
    {
        if (std::chrono::steady_clock::now() > deadline)
        {
            return pred();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

// Captures papper diagnostics while alive. Diagnostics can be reported from
// any thread, including the backend
class DiagnosticCapture
{
  public:
    struct Diagnostic
    {
        papper::diagnostics::DiagnosticLevel level;
        std::string message;
    };

    DiagnosticCapture()
    {
        {
            std::lock_guard lock{ mutex() };
            storage().clear();
        }
        papper::diagnostics::set_diagnostic_handler(&handler);
    }

    ~DiagnosticCapture()
    {
        papper::diagnostics::set_diagnostic_handler(
            &papper::detail::diagnostics::default_diagnostic_handler);
    }

    DiagnosticCapture(const DiagnosticCapture&) = delete;
    DiagnosticCapture& operator=(const DiagnosticCapture&) = delete;

    std::vector<Diagnostic> all() const
    {
        std::lock_guard lock{ mutex() };
        return storage();
    }

    size_t count(papper::diagnostics::DiagnosticLevel level) const
    {
        std::lock_guard lock{ mutex() };
        size_t n = 0;
        for (const auto& d : storage())
        {
            n += d.level == level ? 1 : 0;
        }
        return n;
    }

    // Returns true if any captured diagnostic message contains `text`
    bool contains(std::string_view text) const
    {
        std::lock_guard lock{ mutex() };
        for (const auto& d : storage())
        {
            if (d.message.find(text) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

    void clear()
    {
        std::lock_guard lock{ mutex() };
        storage().clear();
    }

  private:
    static std::mutex& mutex()
    {
        static std::mutex m;
        return m;
    }

    static std::vector<Diagnostic>& storage()
    {
        static std::vector<Diagnostic> s;
        return s;
    }

    static void handler(papper::diagnostics::DiagnosticLevel level,
                        const char* msg) noexcept
    {
        std::lock_guard lock{ mutex() };
        storage().push_back({ level, msg });
    }
};

// Temporary directory that is removed with its contents when destroyed
class TempDir
{
  public:
    TempDir()
    {
        _path = std::filesystem::temp_directory_path()
                / ("papper_test_" + std::to_string(::getpid()) + "_"
                   + unique_name("dir"));
        std::filesystem::create_directories(_path);
    }

    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(_path, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::filesystem::path file(std::string_view name) const
    {
        return _path / name;
    }

    const std::filesystem::path& path() const
    {
        return _path;
    }

  private:
    std::filesystem::path _path;
};

inline std::string read_file(const std::filesystem::path& path)
{
    std::ifstream in{ path, std::ios::binary };
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

inline std::vector<std::string> split_lines(const std::string& content)
{
    std::vector<std::string> lines;
    std::stringstream ss{ content };
    std::string line;
    while (std::getline(ss, line))
    {
        lines.push_back(line);
    }
    return lines;
}

inline std::vector<std::string> read_lines(const std::filesystem::path& path)
{
    return split_lines(read_file(path));
}

// Reads everything that has been written to a FILE* so far
inline std::string read_all(FILE* file)
{
    std::fflush(file);
    std::rewind(file);
    std::string content;
    char buffer[4096];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
    {
        content.append(buffer, n);
    }
    std::fseek(file, 0, SEEK_END);
    return content;
}

// Blocks the backend thread inside a callback until release() is called,
// which lets tests deterministically fill up thread queues
class BackendStaller
{
  public:
    BackendStaller()
    {
        _thread = std::thread([this] {
            papper::run_on_backend(
                [](void* self, void*, void*) {
                    auto* staller = static_cast<BackendStaller*>(self);
                    staller->_stalled.store(true);
                    while (!staller->_released.load())
                    {
                        std::this_thread::yield();
                    }
                },
                this,
                nullptr,
                nullptr);
        });

        REQUIRE(wait_until([this] { return _stalled.load(); }));
    }

    ~BackendStaller()
    {
        release();
    }

    void release()
    {
        _released.store(true);
        if (_thread.joinable())
        {
            _thread.join();
        }
    }

  private:
    std::atomic<bool> _stalled = false;
    std::atomic<bool> _released = false;
    std::thread _thread;
};

// Current UTC time with the precision papper's time points use
inline std::chrono::sys_time<std::chrono::nanoseconds> utc_now()
{
    return std::chrono::time_point_cast<std::chrono::nanoseconds>(
        std::chrono::system_clock::now());
}

} // namespace papper_test
