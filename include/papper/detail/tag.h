#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "static_string.h"

#define PAPPER_TAG_MARKER '$'
#define PAPPER_MAX_TAGS_PER_EVENT 16

// Used to be able to output PAPPER_TAG_MARKER in a static_assert
#define PAPPER_ADD_QUOTES_(s) #s
#define PAPPER_ADD_QUOTES(s) PAPPER_ADD_QUOTES_(s)

namespace papper::detail
{

using TagId = uint64_t;

// https://en.wikipedia.org/wiki/Fowler–Noll–Vo_hash_function
constexpr TagId fnv1a_hash(std::string_view s) noexcept
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (char c : s)
    {
        h ^= static_cast<unsigned char>(c);
        h *= 0x100000001b3ull;
    }
    return h;
}

class Tag
{
  public:
    Tag(std::string name) : _name{ name }, _id{ fnv1a_hash(name) } {}

    Tag(const Tag&) = delete;
    Tag(Tag&&) = delete;
    Tag& operator=(const Tag&) = delete;
    Tag& operator=(Tag&&) = delete;

    std::string_view name() const
    {
        return _name;
    }

    TagId id() const
    {
        return _id;
    }

  private:
    std::string _name;
    TagId _id;
};

struct TagIds
{
    TagId ids[PAPPER_MAX_TAGS_PER_EVENT] = {};
    size_t count = 0;
};

enum class TagParsingError
{
    None,
    EmptyTag,
    NoDelimiter,
    TooManyTags,
    NoTagMarker,
};

struct TagParsingResult
{
    TagIds ids;
    TagParsingError error;
};

template <StaticString Str>
consteval TagParsingResult try_parse_tag_string_impl()
{
    TagIds ids;

    if (Str.size == 0)
    {
        return { ids, TagParsingError::None };
    }

    std::string_view sv{ Str.data.data(), Str.size };

    size_t i = 0;
    while (i < sv.size())
    {
        const char c = sv[i];
        if (c == PAPPER_TAG_MARKER)
        {
            // Start of the first character of the tag not including the
            // marker, i.e. the index of 't' in $tag
            const size_t tag_start = i + 1;

            // Try to find the end of the tag (index of character right
            // after the tag)
            size_t tag_end = tag_start;
            while (tag_end < sv.size() && Str.data[tag_end] != ' '
                   && Str.data[tag_end] != PAPPER_TAG_MARKER)
            {
                tag_end++;
            }

            if (tag_start == tag_end)
            {
                // Parsing error: Empty tag
                // Return empty ids
                ids.count = 0;
                return { ids, TagParsingError::EmptyTag };
            }

            if (tag_end < sv.size() && sv[tag_end] == PAPPER_TAG_MARKER)
            {
                // Parsing error: No space delimiter between tags
                // Return empty ids
                ids.count = 0;
                return { ids, TagParsingError::NoDelimiter };
            }

            if (ids.count == PAPPER_MAX_TAGS_PER_EVENT)
            {
                // Parsing error: Too many tags
                // Return empty ids
                ids.count = 0;
                return { ids, TagParsingError::TooManyTags };
            }

            // Hash the tag string
            std::string_view tag_sv
                = sv.substr(tag_start, tag_end - tag_start);
            TagId tag_id = fnv1a_hash(tag_sv);
            ids.ids[ids.count++] = tag_id;

            i = tag_end;
        }
        else if (c == ' ')
        {
            i++;
            continue;
        }
        else
        {
            // Parsing error: No tag marker before tag
            // Return empty ids
            ids.count = 0;
            return { ids, TagParsingError::NoTagMarker };
        }
    }

    return { ids, TagParsingError::None };
}

template <StaticString Str>
consteval TagIds try_parse_tag_string()
{
    constexpr TagParsingResult result = try_parse_tag_string_impl<Str>();

    static_assert(result.error != TagParsingError::EmptyTag,
                  "found empty tag marker");
    static_assert(result.error != TagParsingError::NoDelimiter,
                  "multiple tags must be space delimited");
    static_assert(result.error != TagParsingError::TooManyTags,
                  "too many tags in tag string (max = " PAPPER_ADD_QUOTES(
                      PAPPER_MAX_TAGS_PER_EVENT) ")");
    static_assert(
        result.error != TagParsingError::NoTagMarker,
        "tags must begin with " PAPPER_ADD_QUOTES(PAPPER_TAG_MARKER));

    return result.ids;
}

template <StaticString Str>
constexpr TagIds operator""_t()
{
    return try_parse_tag_string<Str>();
}

}
