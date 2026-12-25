#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "papper/detail/globals.h"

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
  public:
    consteval TagSet() {}

    consteval TagSet(const Tag& tag) : _tag_ids{ tag.id() }, _tag_names{ tag.name() }, _n_tags{ 1 }
    {
        push_char_to_display_name(PAPPER_TAG_MARKER);
        for (char c : tag.name())
        {
            push_char_to_display_name(c);
        }
    }

    consteval void push_char_to_display_name(char c)
    {
        // TODO: throw?
        if (_display_name_size < PAPPER_MAX_TAG_SET_DISPLAY_SIZE)
        {
            _display_name[_display_name_size++] = c;
        }
    }

    consteval void push_to_display_name(std::string_view str)
    {
        if (str.empty())
        {
            return;
        }

        for (char c : str)
        {
            push_char_to_display_name(c);
        }
    }

    constexpr std::string_view display_name_sv() const
    {
        return { _display_name, _display_name_size };
    }

    friend consteval TagSet operator|(const TagSet& lhs, const TagSet& rhs);

    // Returns whether or not the tags contain the given tag
    constexpr bool contains(const Tag& tag) const
    {
        return contains(tag.id());
    }

    constexpr const TagId* get_ids() const
    {
        return _tag_ids;
    }

    constexpr std::span<const std::string_view> names() const
    {
        return { _tag_names, _n_tags };
    }

    constexpr size_t n_tags() const
    {
        return _n_tags;
    }

    // Returns whether or not the tags contain the given tag id
    constexpr bool contains(const TagId tag_id) const
    {
        for (size_t i = 0; i < _n_tags; i++)
        {
            TagId id = _tag_ids[i];
            if (tag_id == id)
            {
                return true;
            }
        }

        return false;
    }

  private:
    TagId _tag_ids[PAPPER_MAX_TAGS_PER_EVENT] = {};
    std::string_view _tag_names[PAPPER_MAX_TAGS_PER_EVENT] = {};
    char _display_name[PAPPER_MAX_TAG_SET_DISPLAY_SIZE] = {};
    size_t _n_tags = 0;
    size_t _display_name_size = 0;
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

    if (lhs._n_tags > 0 && rhs._n_tags > 0)
    {
        result.push_char_to_display_name(' ');
    }
    result.push_to_display_name(rhs.display_name_sv());

    return result;
}

}
