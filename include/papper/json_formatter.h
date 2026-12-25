#pragma once

#include <iterator>
#include <span>
#include <string>
#include <string_view>

#include <fmt/compile.h>
#include <fmt/format.h>

#include "papper/field.h"
#include "papper/level.h"
#include "papper/string_helpers.h"
#include "papper/structured_formatter.h"
#include "papper/tag.h"

namespace papper
{

// The key names used in the JSON output. Values with an empty key are left out
struct JsonConfig
{
    std::string timestamp = "timestamp"; // ISO 8601 in UTC
    std::string level = "level";
    std::string file = "file";
    std::string line = "line";
    std::string function = "function";
    std::string thread = "thread";
    std::string tags = "tags";
    std::string message = "message";
    std::string named_fields = "fields";

    // Add named fields directly to the top-level json object instead of in an
    // object under the fields key
    //
    // A named field with the same name as one of the other keys is prefixed
    // with the named_fields key, e.g. "fields.level"
    bool flatten_named_fields = false;
};

// Formats each event as a JSON object on a single line
//
// The thread name, tags and named fields are left out of events that don't
// have any
class JsonFormatter : public StructuredFormatter
{
  public:
    explicit JsonFormatter(const JsonConfig& config = {})
        : _keys{
              .timestamp = to_json_key(config.timestamp),
              .level = to_json_key(config.level),
              .file = to_json_key(config.file),
              .line = to_json_key(config.line),
              .function = to_json_key(config.function),
              .thread = to_json_key(config.thread),
              .tags = to_json_key(config.tags),
              .message = to_json_key(config.message),
              .named_fields = to_json_key(config.named_fields),
              .flatten_named_fields = config.flatten_named_fields,
          }
    {
    }

    void format(const LogEventData& data, std::string& out) const override
    {
        out += '{';

        bool is_first = true;

        // Returns false if the value should be left out
        const auto try_append_key
            = [&out, &is_first](const std::string_view key) {
                  if (key.empty())
                  {
                      return false;
                  }
                  if (!is_first)
                  {
                      out += ',';
                  }
                  is_first = false;
                  out += key;
                  return true;
              };

        if (try_append_key(_keys.timestamp))
        {
            out += '"';
            append_timestamp(out, data.timepoint);
            out += '"';
        }
        if (try_append_key(_keys.level))
        {
            append_escaped_and_quoted(out, level_name(data.level));
        }
        if (try_append_key(_keys.file))
        {
            append_escaped_and_quoted(
                out,
                data.filename.substr(data.filename.find_last_of("/\\") + 1));
        }
        if (try_append_key(_keys.line))
        {
            fmt::format_to(
                std::back_inserter(out), FMT_COMPILE("{}"), data.linenumber);
        }
        if (try_append_key(_keys.function))
        {
            append_escaped_and_quoted(out, data.function_name);
        }
        if (!data.thread_name.empty() && try_append_key(_keys.thread))
        {
            append_escaped_and_quoted(out, data.thread_name);
        }
        if (data.tags.n_tags() > 0 && try_append_key(_keys.tags))
        {
            append_tags(out, data.tags);
        }
        if (try_append_key(_keys.message))
        {
            append_escaped_and_quoted(out, data.message);
        }
        if (_keys.flatten_named_fields)
        {
            if (!_keys.named_fields.empty())
            {
                for (const NamedField& field : data.named_fields)
                {
                    try_append_key(to_flattened_key(field.name));
                    append_field_value(out, field);
                }
            }
        }
        else if (!data.named_fields.empty()
                 && try_append_key(_keys.named_fields))
        {
            out += '{';
            append_fields(out, data.named_fields, "null");
            out += '}';
        }

        out += "}\n";
    }

  private:
    // Surrounds a key in "" and adds a : to the end
    std::string to_json_key(const std::string_view name) const
    {
        std::string key;
        if (!name.empty())
        {
            append_escaped_and_quoted(key, name);
            key += ':';
        }
        return key;
    }

    bool is_reserved_key(const std::string_view key) const
    {
        return key == _keys.timestamp || key == _keys.level
               || key == _keys.file || key == _keys.line
               || key == _keys.function || key == _keys.thread
               || key == _keys.tags || key == _keys.message;
    }

    std::string_view to_flattened_key(const std::string_view name) const
    {
        std::string& key = _flattened_key_buffer;
        key.clear();

        append_escaped_and_quoted(key, name);
        key += ':';

        // Append the _keys.named_fields key name as a prefix if the named
        // field has a reserved name
        if (is_reserved_key(key))
        {
            // _keys.named_fields is quoted and with a colon at the end like
            // this: "fields":
            // So don't copy the last two chars
            const size_t prefix_length = _keys.named_fields.size() - 2;
            std::string_view prefix{ _keys.named_fields.data(),
                                     prefix_length };
            key.replace(0, 1, prefix);
            key.insert(prefix_length, 1, '.');
        }

        return key;
    }

    void append_tags(std::string& out, const TagSetView& tags) const
    {
        out += '[';

        bool is_first = true;

        for (const std::string_view name : tags.names())
        {
            if (!is_first)
            {
                out += ',';
            }

            is_first = false;
            append_escaped_and_quoted(out, name);
        }

        out += ']';
    }

    std::string_view level_name(LogLevel level) const
    {
        switch (level)
        {
        case LogLevel::Trace:
            return "TRACE";
        case LogLevel::Debug:
            return "DEBUG";
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warn:
            return "WARN";
        case LogLevel::Error:
            return "ERROR";
        case LogLevel::Fatal:
            return "FATAL";
        }
        return "UNKNOWN";
    }

  private:
    JsonConfig _keys;
    mutable std::string _flattened_key_buffer;
};

}
