#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "papper/detail/globals.h"
#include "papper/string_helpers.h"

namespace papper
{

using TagId = uint64_t;

}

namespace papper::detail
{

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

template <uint16_t N>
class SizedTagSet;

}

namespace papper
{

class Tag
{
  public:
    consteval explicit Tag(std::string_view name)
        : _name{ name }, _id{ detail::fnv1a_hash(name) }
    {
    }

    Tag(const Tag&) = delete;
    Tag(Tag&&) = delete;
    Tag& operator=(const Tag&) = delete;
    Tag& operator=(Tag&&) = delete;

    constexpr std::string_view name() const
    {
        return _name;
    }

    constexpr TagId id() const
    {
        return _id;
    }

  private:
    std::string_view _name;
    TagId _id;
};

class TagSet
{
    template <uint16_t>
    friend class detail::SizedTagSet;

  public:
    consteval TagSet() {}

    consteval TagSet(const Tag& tag)
        : _tag_ids{ tag.id() }, _tag_names{ tag.name() }, _n_tags{ 1 }
    {
    }

    consteval size_t n_tags() const
    {
        return _n_tags;
    }

    friend consteval TagSet operator|(const TagSet& lhs, const TagSet& rhs);

  private:
    TagId _tag_ids[PAPPER_MAX_TAGS_PER_EVENT] = {};
    std::string_view _tag_names[PAPPER_MAX_TAGS_PER_EVENT] = {};
    size_t _n_tags = 0;
};

consteval TagSet operator|(const TagSet& lhs, const TagSet& rhs)
{
    TagSet result = lhs;
    for (size_t i = 0; i < rhs._n_tags; i++)
    {
        if (result._n_tags == PAPPER_MAX_TAGS_PER_EVENT)
        {
            throw "too many tags";
        }

        result._tag_ids[result._n_tags] = rhs._tag_ids[i];
        result._tag_names[result._n_tags] = rhs._tag_names[i];
        result._n_tags++;
    }

    return result;
}

class TagSetView
{
  public:
    consteval TagSetView(const TagId* ids, const std::string_view* names,
                         const uint16_t n_tags)
        : _tag_ids{ ids }, _tag_names{ names }, _n_tags{ n_tags }
    {
    }

    constexpr std::span<const TagId> get_ids() const
    {
        return { _tag_ids, _n_tags };
    }

    constexpr std::span<const std::string_view> names() const
    {
        return { _tag_names, _n_tags };
    }

    constexpr uint16_t n_tags() const
    {
        return _n_tags;
    }

    // Returns whether or not the tag set contains the given tag
    constexpr bool contains(const Tag& tag) const
    {
        return contains(tag.id());
    }

    // Returns whether or not the tag set contains the given tag
    constexpr bool contains(const TagId tag_id) const
    {
        for (size_t i = 0; i < _n_tags; i++)
        {
            if (tag_id == _tag_ids[i])
            {
                return true;
            }
        }

        return false;
    }

  private:
    const TagId* _tag_ids;
    const std::string_view* _tag_names;
    const uint16_t _n_tags;
};

}

namespace papper::detail
{

template <uint16_t N>
class SizedTagSet
{
  public:
    consteval SizedTagSet(const TagSet& tag_set)
    {
        for (size_t i = 0; i < tag_set._n_tags; i++)
        {
            _tag_ids[i] = tag_set._tag_ids[i];
            _tag_names[i] = tag_set._tag_names[i];
        }
    }

    consteval TagSetView get_view() const
    {
        return TagSetView{ _tag_ids.data(), _tag_names.data(), N };
    }

  private:
    std::array<TagId, N> _tag_ids;
    std::array<std::string_view, N> _tag_names;
};

}
