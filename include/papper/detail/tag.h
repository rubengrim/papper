#pragma once

#include <cstdint>
#include <string_view>

#define PAPPER_TAG_MARKER '#'
#define PAPPER_MAX_TAGS_PER_EVENT 16
#define PAPPER_MAX_TAG_BUNDLE_DISPLAY_SIZE 16 * 20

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

    constexpr detail::TagId id() const
    {
        return _id;
    }

  private:
    std::string_view _name;
    detail::TagId _id;
};

class TagBundle
{
  public:
    consteval TagBundle() {};
    consteval TagBundle(const Tag& tag) : _ids{ tag.id() }, _n_tags{ 1 }
    {
        push_char_to_display_name(PAPPER_TAG_MARKER);
        for (char c : tag.name())
        {
            push_char_to_display_name(c);
        }
        push_char_to_display_name(' ');
    }

    consteval void push_char_to_display_name(char c)
    {
        // TODO: throw?
        if (_display_name_size < PAPPER_MAX_TAG_BUNDLE_DISPLAY_SIZE)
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

    friend consteval TagBundle operator|(const TagBundle& lhs,
                                         const TagBundle& rhs);

  private:
    detail::TagId _ids[PAPPER_MAX_TAGS_PER_EVENT] = {};
    char _display_name[PAPPER_MAX_TAG_BUNDLE_DISPLAY_SIZE] = {};
    size_t _n_tags = 0;
    size_t _display_name_size = 0;
};

consteval TagBundle operator|(const TagBundle& lhs, const TagBundle& rhs)
{
    TagBundle result = lhs;
    for (size_t i = 0; i < rhs._n_tags; i++)
    {
        if (result._n_tags == PAPPER_MAX_TAGS_PER_EVENT)
        {
            throw "too many tags";
        }

        result._ids[result._n_tags] = rhs._ids[i];
        result._n_tags++;
    }

    result.push_to_display_name(rhs._display_name);

    return result;
}

}
