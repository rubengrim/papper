// Integration tests for tag exclusivity: make_exclusive() and
// clear_exclusivity()
//
// Exclusivity state lives in the backend for the whole process, so every test
// uses its own tags and sinks. A failing test can then not leak exclusivity
// into the tests that run after it

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

#include "helpers/test_helpers.h"
#include "papper/filter.h"
#include "papper/papper.h"

using namespace papper_test;
using papper::LogLevel;
namespace filter = papper::filter;

using Strings = std::vector<std::string>;

TEST_SUITE("Tag exclusivity")
{

    TEST_CASE("events without exclusive tags still reach every sink")
    {
        static constexpr papper::Tag exclusive{ "untagged_exclusive" };
        static constexpr papper::Tag normal{ "untagged_normal" };

        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        papper::make_exclusive(exclusive, a);

        PAPPER_INFO("untagged");
        PAPPER_INFO(normal, "normal tag");
        sync_backend();

        CHECK(a->messages() == Strings{ "untagged", "normal tag" });
        CHECK(b->messages() == Strings{ "untagged", "normal tag" });

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("an exclusive tag only reaches the sinks it is exclusive to")
    {
        static constexpr papper::Tag exclusive{ "only_exclusive" };

        auto a = make_sink();
        auto b = make_sink();
        auto c = make_sink();
        papper::set_sinks(a, b, c);

        SUBCASE("one sink")
        {
            papper::make_exclusive(exclusive, b);
            PAPPER_INFO(exclusive, "exclusive");
            sync_backend();

            CHECK(a->messages().empty());
            CHECK(b->messages() == Strings{ "exclusive" });
            CHECK(c->messages().empty());
        }

        SUBCASE("several sinks")
        {
            papper::make_exclusive(exclusive, a, c);
            PAPPER_INFO(exclusive, "exclusive");
            sync_backend();

            CHECK(a->messages() == Strings{ "exclusive" });
            CHECK(b->messages().empty());
            CHECK(c->messages() == Strings{ "exclusive" });
        }

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("a non-exclusive tag does not widen an exclusive tag")
    {
        static constexpr papper::Tag exclusive{ "mixed_exclusive" };
        static constexpr papper::Tag normal{ "mixed_normal" };

        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        papper::make_exclusive(exclusive, a);

        PAPPER_INFO(exclusive | normal, "exclusive first");
        PAPPER_INFO(normal | exclusive, "normal first");
        sync_backend();

        CHECK(a->messages() == Strings{ "exclusive first", "normal first" });
        CHECK(b->messages().empty());

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE(
        "an event with several exclusive tags reaches the union of their "
        "sinks")
    {
        static constexpr papper::Tag exclusive_a{ "union_a" };
        static constexpr papper::Tag exclusive_b{ "union_b" };

        auto a = make_sink();
        auto b = make_sink();
        auto c = make_sink();
        papper::set_sinks(a, b, c);
        papper::make_exclusive(exclusive_a, a);
        papper::make_exclusive(exclusive_b, b);

        PAPPER_INFO(exclusive_a | exclusive_b, "both");
        sync_backend();

        CHECK(a->messages() == Strings{ "both" });
        CHECK(b->messages() == Strings{ "both" });
        CHECK(c->messages().empty());

        papper::clear_exclusivity(exclusive_a);
        papper::clear_exclusivity(exclusive_b);
    }

    TEST_CASE("calling make_exclusive again replaces the set of sinks")
    {
        static constexpr papper::Tag exclusive{ "replace_exclusive" };

        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);

        papper::make_exclusive(exclusive, a);
        PAPPER_INFO(exclusive, "first");
        papper::make_exclusive(exclusive, b);
        PAPPER_INFO(exclusive, "second");
        sync_backend();

        CHECK(a->messages() == Strings{ "first" });
        CHECK(b->messages() == Strings{ "second" });

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("clear_exclusivity")
    {
        static constexpr papper::Tag exclusive{ "clear_exclusive" };
        static constexpr papper::Tag other{ "clear_other" };

        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);

        SUBCASE("sends the tag to every sink again")
        {
            papper::make_exclusive(exclusive, a);
            PAPPER_INFO(exclusive, "exclusive");
            papper::clear_exclusivity(exclusive);
            PAPPER_INFO(exclusive, "cleared");
            sync_backend();

            CHECK(a->messages() == Strings{ "exclusive", "cleared" });
            CHECK(b->messages() == Strings{ "cleared" });
        }

        SUBCASE("only clears the given tag")
        {
            papper::make_exclusive(exclusive, a);
            papper::make_exclusive(other, a);
            papper::clear_exclusivity(exclusive);
            PAPPER_INFO(exclusive, "cleared");
            PAPPER_INFO(other, "still exclusive");
            sync_backend();

            CHECK(a->messages() == Strings{ "cleared", "still exclusive" });
            CHECK(b->messages() == Strings{ "cleared" });

            papper::clear_exclusivity(other);
        }

        SUBCASE("does nothing for a tag that is not exclusive")
        {
            DiagnosticCapture diagnostics;
            papper::clear_exclusivity(exclusive);
            PAPPER_INFO(exclusive, "never exclusive");
            sync_backend();

            CHECK(a->messages() == Strings{ "never exclusive" });
            CHECK(b->messages() == Strings{ "never exclusive" });
            CHECK(diagnostics.all().empty());
        }
    }

    TEST_CASE("the filters and levels of an exclusive sink still apply")
    {
        static constexpr papper::Tag exclusive{ "filtered_exclusive" };
        static constexpr papper::Tag normal{ "filtered_normal" };

        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        papper::make_exclusive(exclusive, a);

        SUBCASE("filter")
        {
            a->set_filter(filter::none_of(normal));
            PAPPER_INFO(exclusive, "passes");
            PAPPER_INFO(exclusive | normal, "filtered");
            sync_backend();

            CHECK(a->messages() == Strings{ "passes" });
            CHECK(b->messages().empty());
        }

        SUBCASE("level")
        {
            a->set_min_level(LogLevel::Warn);
            PAPPER_INFO(exclusive, "too low");
            PAPPER_WARN(exclusive, "high enough");
            sync_backend();

            CHECK(a->messages() == Strings{ "high enough" });
            CHECK(b->messages().empty());
        }

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("filters do not override exclusivity")
    {
        static constexpr papper::Tag exclusive{ "override_exclusive" };

        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        papper::make_exclusive(exclusive, a);

        SUBCASE("global filter")
        {
            papper::set_filter(filter::accept_all());
        }

        SUBCASE("filter on the excluded sink")
        {
            b->set_filter(filter::any_of(exclusive));
        }

        PAPPER_INFO(exclusive, "exclusive");
        sync_backend();

        CHECK(a->messages() == Strings{ "exclusive" });
        CHECK(b->messages().empty());

        papper::clear_filter();
        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("sinks created after make_exclusive do not receive the tag")
    {
        static constexpr papper::Tag exclusive{ "later_exclusive" };

        auto a = make_sink();
        papper::make_exclusive(exclusive, a);
        auto later = make_sink();
        papper::set_sinks(a, later);

        PAPPER_INFO(exclusive, "exclusive");
        PAPPER_INFO("untagged");
        sync_backend();

        CHECK(a->messages() == Strings{ "exclusive", "untagged" });
        CHECK(later->messages() == Strings{ "untagged" });

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE(
        "a tag exclusive to an inactive sink reaches no sink until it is "
        "registered")
    {
        static constexpr papper::Tag exclusive{ "inactive_exclusive" };

        auto active = make_sink();
        auto inactive = make_sink();
        papper::set_sinks(active);
        papper::make_exclusive(exclusive, inactive);

        PAPPER_INFO(exclusive, "while inactive");
        sync_backend();
        CHECK(active->messages().empty());
        CHECK(inactive->messages().empty());

        papper::register_sink(inactive);
        PAPPER_INFO(exclusive, "after register");
        sync_backend();
        CHECK(active->messages().empty());
        CHECK(inactive->messages() == Strings{ "after register" });

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("removing a sink that a tag is exclusive to")
    {
        static constexpr papper::Tag exclusive{ "removed_exclusive" };

        auto a = make_sink();
        auto b = make_sink();
        auto c = make_sink();
        papper::set_sinks(a, b, c);

        SUBCASE("keeps the tag exclusive to the remaining sinks")
        {
            papper::make_exclusive(exclusive, a, b);
            papper::remove_sink(a);
            PAPPER_INFO(exclusive, "exclusive");
            sync_backend();

            CHECK(a->messages().empty());
            CHECK(b->messages() == Strings{ "exclusive" });
            CHECK(c->messages().empty());
        }

        SUBCASE("does not send the tag to other sinks if it was the last one")
        {
            papper::make_exclusive(exclusive, a);
            papper::remove_sink(a);
            PAPPER_INFO(exclusive, "exclusive");
            PAPPER_INFO("untagged");
            sync_backend();

            CHECK(a->messages().empty());
            CHECK(b->messages() == Strings{ "untagged" });
            CHECK(c->messages() == Strings{ "untagged" });
        }

        SUBCASE("keeps the tag exclusive to a new sink with the same name")
        {
            const std::string name = unique_name("recreated");
            auto old_sink = papper::get_or_create_sink<TestSink>(name);
            papper::make_exclusive(exclusive, old_sink);
            papper::remove_sink(old_sink);

            auto new_sink = papper::get_or_create_sink<TestSink>(name);
            REQUIRE(new_sink != old_sink);
            papper::register_sink(new_sink);
            PAPPER_INFO(exclusive, "exclusive");
            sync_backend();

            CHECK(old_sink->messages().empty());
            CHECK(new_sink->messages() == Strings{ "exclusive" });
            CHECK(a->messages().empty());
            CHECK(b->messages().empty());
            CHECK(c->messages().empty());
        }

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("make_exclusive ignores the call if a sink is nullptr")
    {
        static constexpr papper::Tag exclusive{ "null_exclusive" };

        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);

        DiagnosticCapture diagnostics;

        SUBCASE("tag that was not exclusive stays non-exclusive")
        {
            papper::make_exclusive(exclusive, a, std::shared_ptr<TestSink>{});
            PAPPER_INFO(exclusive, "message");
            sync_backend();

            CHECK(a->messages() == Strings{ "message" });
            CHECK(b->messages() == Strings{ "message" });
        }

        SUBCASE("earlier exclusivity is kept")
        {
            papper::make_exclusive(exclusive, a);
            papper::make_exclusive(exclusive, std::shared_ptr<TestSink>{}, b);
            PAPPER_INFO(exclusive, "message");
            sync_backend();

            CHECK(a->messages() == Strings{ "message" });
            CHECK(b->messages().empty());
        }

        CHECK(diagnostics.count(papper::diagnostics::DiagnosticLevel::Warning)
              == 1);
        CHECK(diagnostics.contains("make_exclusive()"));

        papper::clear_exclusivity(exclusive);
    }

    TEST_CASE("exclusivity works with a large number of sinks")
    {
        static constexpr papper::Tag exclusive{ "many_sinks_exclusive" };

        std::vector<std::shared_ptr<TestSink>> sinks;
        papper::set_sinks();
        for (int i = 0; i < 100; i++)
        {
            sinks.push_back(make_sink());
            papper::register_sink(sinks.back());
        }

        papper::make_exclusive(exclusive, sinks.back());
        PAPPER_INFO(exclusive, "exclusive");
        PAPPER_INFO("untagged");
        sync_backend();

        for (size_t i = 0; i < sinks.size() - 1; i++)
        {
            CAPTURE(i);
            CHECK(sinks[i]->messages() == Strings{ "untagged" });
        }
        CHECK(sinks.back()->messages() == Strings{ "exclusive", "untagged" });

        papper::clear_exclusivity(exclusive);
    }

} // TEST_SUITE
