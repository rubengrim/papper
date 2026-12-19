#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>

#include "papper/detail/diagnostics.h"
#include "papper/log_event.h"
#include "papper/sink.h"

namespace papper
{

using namespace papper::detail;

class FileSink final : public Sink
{
  public:
    FileSink(const std::filesystem::path& path, const bool truncate = true)
    {
        FILE* file = std::fopen(path.c_str(), truncate ? "w" : "a");
        if (file != nullptr)
        {
            _file = file;
        }
        else
        {
            diagnostics::report(
                DiagnosticLevel::Error,
                "Failed to open file %s during FileSink construction: %s",
                path.c_str(),
                std::strerror(errno));
            _file = nullptr;
        }
    }

    FileSink(FILE* file)
    {
        if (file == nullptr)
        {
            diagnostics::report(DiagnosticLevel::Error,
                                "Constructing FileSink with nullptr FILE*");
        }

        _file = file;
    }

    ~FileSink()
    {
        flush();
        close_file(_file);
    }

    void set_flush_buffer_size(const size_t size)
    {
        size_t* size_ptr = new size_t{ size };

        run_on_backend(
            [](void* self, void* size_ptr, void*) {
                FileSink* self_t = (FileSink*)self;
                size_t size = *(size_t*)size_ptr;
                self_t->_buffer.reserve(size);
                self_t->_buffer_flush_size = size;
            },
            this,
            size_ptr,
            nullptr);
    }

  private:
    void write(const LogEventData& data) override
    {
        format_log_event_to(_buffer, data, false);
        _buffer.push_back('\n');

        if (_buffer.size() >= _buffer_flush_size)
        {
            flush();
        }
    }

    void flush() override
    {
        if (_file != nullptr) [[likely]]
        {
            std::fwrite(_buffer.data(), 1, _buffer.size(), _file);
            std::fflush(_file);
            _buffer.clear();
        }
    }

    bool is_valid(std::string& reason) const override
    {
        if (_file == nullptr)
        {
            reason = "No output file";
            return false;
        }
        else
        {
            return true;
        }
    }

    void close_file(FILE* file)
    {
        if (file != nullptr)
        {
            int res = std::fclose(file);
            if (res != 0)
            {
                diagnostics::report(DiagnosticLevel::Error,
                                    "Failed to close file: %s",
                                    std::strerror(errno));
            }
        }
    }

  private:
    FILE* _file;
    std::string _buffer;
    size_t _buffer_flush_size = 128000;
};
}
