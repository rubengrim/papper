#include <doctest/doctest.h>

#include <algorithm>
#include <initializer_list>
#include <string_view>

#include "papper/tag.h"

using papper::Tag;
using papper::TagSet;
using papper::TagSetView;
using papper::detail::SizedTagSet;
using papper::detail::fnv1a_hash;

namespace
{

constexpr Tag net{ "net" };
constexpr Tag db{ "db" };
constexpr Tag ui{ "ui" };
constexpr Tag unused{ "unused" };

bool has_names(const TagSetView& tags,
               std::initializer_list<std::string_view> expected)
{
    return tags.n_tags() == expected.size()
           && std::ranges::equal(tags.names(), expected);
}

} // namespace

TEST_SUITE("TagSet")
{

    TEST_CASE("fnv1a hash matches the reference values")
    {
        // Reference values for 64 bit FNV-1a
        static_assert(fnv1a_hash("") == 0xcbf29ce484222325ull);
        static_assert(fnv1a_hash("a") == 0xaf63dc4c8601ec8cull);
        static_assert(fnv1a_hash("foobar") == 0x85944171f73967e8ull);

        CHECK(fnv1a_hash("net") != fnv1a_hash("db"));
        CHECK(fnv1a_hash("net") == fnv1a_hash(std::string_view{ "net" }));
    }

    TEST_CASE("Tag holds its name and the hash of the name as id")
    {
        static_assert(net.name() == "net");
        static_assert(net.id() == fnv1a_hash("net"));
        static_assert(db.id() != net.id());

        // Tags with the same name are the same tag
        constexpr Tag net2{ "net" };
        static_assert(net2.id() == net.id());
    }

    TEST_CASE("default constructed TagSet is empty")
    {
        static_assert(TagSet{}.n_tags() == 0);

        static constexpr SizedTagSet<0> sized{ TagSet{} };
        constexpr TagSetView empty = sized.get_view();
        static_assert(empty.n_tags() == 0);
        static_assert(empty.names().empty());
        static_assert(empty.get_ids().empty());
        static_assert(!empty.contains(net));
    }

    TEST_CASE("TagSet from a single tag")
    {
        static constexpr SizedTagSet<1> sized{ net };
        constexpr TagSetView tags = sized.get_view();
        static_assert(tags.contains(net));
        static_assert(tags.contains(net.id()));
        static_assert(!tags.contains(db));
        CHECK(has_names(tags, { "net" }));
    }

    TEST_CASE("combining tags with operator|")
    {
        static constexpr SizedTagSet<3> sized{ net | db | ui };
        constexpr TagSetView tags = sized.get_view();

        static_assert(tags.contains(net));
        static_assert(tags.contains(db));
        static_assert(tags.contains(ui));
        static_assert(!tags.contains(unused));

        // The tags are kept in the order they were combined, and the ids are
        // in the same order as the names
        CHECK(has_names(tags, { "net", "db", "ui" }));
        static_assert(tags.get_ids().size() == 3);
        static_assert(tags.get_ids()[0] == net.id()
                      && tags.get_ids()[1] == db.id()
                      && tags.get_ids()[2] == ui.id());

        static constexpr SizedTagSet<3> reversed{ ui | db | net };
        CHECK(has_names(reversed.get_view(), { "ui", "db", "net" }));
    }

    TEST_CASE("combining TagSet bundles")
    {
        constexpr TagSet a = net | db;
        constexpr TagSet b = ui | unused;
        constexpr TagSet all = a | b;
        static_assert(all.n_tags() == 4);

        static constexpr SizedTagSet<4> sized{ all };
        CHECK(has_names(sized.get_view(), { "net", "db", "ui", "unused" }));

        // Combining with an empty bundle changes nothing
        static constexpr SizedTagSet<2> with_empty{ a | TagSet{} };
        CHECK(has_names(with_empty.get_view(), { "net", "db" }));
        static constexpr SizedTagSet<2> empty_first{ TagSet{} | a };
        CHECK(has_names(empty_first.get_view(), { "net", "db" }));
        static_assert((TagSet{} | TagSet{}).n_tags() == 0);
    }

    TEST_CASE("the maximum number of tags can be combined")
    {
        constexpr Tag t0{ "t0" }, t1{ "t1" }, t2{ "t2" }, t3{ "t3" },
            t4{ "t4" }, t5{ "t5" }, t6{ "t6" }, t7{ "t7" }, t8{ "t8" },
            t9{ "t9" }, t10{ "t10" }, t11{ "t11" }, t12{ "t12" }, t13{ "t13" },
            t14{ "t14" }, t15{ "t15" };

        static_assert(PAPPER_MAX_TAGS_PER_EVENT == 16);
        static constexpr SizedTagSet<16> sized{ t0 | t1 | t2 | t3 | t4 | t5
                                                | t6 | t7 | t8 | t9 | t10 | t11
                                                | t12 | t13 | t14 | t15 };
        constexpr TagSetView tags = sized.get_view();

        static_assert(tags.contains(t0));
        static_assert(tags.contains(t7));
        static_assert(tags.contains(t15));
        static_assert(!tags.contains(net));
        CHECK(has_names(tags,
                        { "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7", "t8",
                          "t9", "t10", "t11", "t12", "t13", "t14", "t15" }));
    }

} // TEST_SUITE("TagSet")
