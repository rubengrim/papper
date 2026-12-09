#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>

#include "diagnostics.h"
#include "sink.h"

namespace papper::detail
{

class FileSink final : public Sink
{
  public:
    FileSink(const std::filesystem::path& path, const bool truncate = true)
    {
        FILE* file = std::fopen(path.c_str(), truncate ? "w" : "a");
        if (file == nullptr)
        {
            diagnostics::report(
                DiagnosticLevel::Error,
                "Failed to open file %s during FileSink construction: %s",
                path.c_str(),
                std::strerror(errno));
            _file = nullptr;
        }
        else
        {
            close_file(_file);
            _file = file;
        }
    }

    ~FileSink()
    {
        flush();
        close_file(_file);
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

    void write(const LogEventData& data) override
    {
        format_log_event(data, _buffer, false);
        _buffer.push_back('\n');
        flush();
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

  private:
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
    FILE* _file = nullptr;
    std::string _buffer;
};

}
