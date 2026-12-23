#pragma once

#include <source_location>
#include <span>
#include <string>

#include "papper/codec.h"
#include "papper/detail/field.h"
#include "papper/level.h"
#include "papper/tag.h"

namespace papper::detail
{

struct CallSiteStaticData
{
    LogLevel level;
    TagSet tags;
    void (*decoding_fn)(std::string&, std::string&, std::span<NamedField>&,
                        const std::byte*&);
    std::source_location location;
};

struct EventHeader
{
    const detail::CallSiteStaticData* static_data;
    uint64_t timestamp;
    size_t payload_size;
};

// Check that the header isn't padded, since it's encoded field by field into
// the buffer, but decoded as a whole
static_assert(sizeof(EventHeader)
              == sizeof(detail::CallSiteStaticData*) + sizeof(uint64_t)
                     + sizeof(size_t));
}

namespace papper
{

template <>
struct Codec<detail::EventHeader>
{
    using DecodedT = detail::EventHeader;

    static size_t encoded_size(const detail::EventHeader&)
    {
        return sizeof(detail::EventHeader);
    }

    // EventHeader is always encoded element by element for performance
    // reasons, so this function is never called
    static void encode(std::byte*& buffer, const detail::EventHeader& arg,
                       const size_t size)
    {
        std::memcpy(buffer, &arg, size);
        buffer += size;
    }

    static void decode(const std::byte*& buffer, DecodedT& arg)
    {
        std::memcpy(&arg, buffer, sizeof(detail::EventHeader));
        buffer += sizeof(detail::EventHeader);
    }
};

}
