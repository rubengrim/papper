// Integration tests with a large number of sinks. Kept in a separate process
// since the sink store is a process-wide singleton that can't be reset, and
// these tests rely on which id each sink gets

#include <doctest/doctest.h>

#include <vector>

#include "helpers/test_helpers.h"
#include "papper/papper.h"

using namespace papper_test;

namespace
{

constexpr size_t n_sinks = 200;

// All sinks are created by the first test case. sinks[i] has id i, and
// sinks[0] is the default console sink
std::vector<std::shared_ptr<papper::Sink>> sinks;

std::shared_ptr<TestSink> test_sink(size_t id)
{
    REQUIRE(id > 0);
    REQUIRE(id < sinks.size());
    return std::static_pointer_cast<TestSink>(sinks[id]);
}

void clear_all()
{
    for (size_t id = 1; id < sinks.size(); id++)
    {
        test_sink(id)->clear();
    }
}

} // namespace

TEST_SUITE("ManySinks")
{

    TEST_CASE("sinks get consecutive ids and can be looked up by name")
    {
        // Starts the backend, which creates the default sink with id 0
        sync_backend();
        sinks.push_back(papper::get_default_sink());
        REQUIRE(sinks[0]->get_id() == 0);

        for (size_t i = 1; i < n_sinks; i++)
        {
            auto sink = papper::get_or_create_sink<TestSink>(
                "many_sinks_" + std::to_string(i));
            REQUIRE(sink != nullptr);
            CHECK(sink->get_id() == i);
            sinks.push_back(sink);
        }

        for (size_t i = 1; i < n_sinks; i++)
        {
            CAPTURE(i);
            CHECK(papper::get_or_create_sink<TestSink>("many_sinks_"
                                                       + std::to_string(i))
                  == sinks[i]);
        }
    }

    TEST_CASE("every sink id can be activated on its own")
    {
        REQUIRE(sinks.size() == n_sinks);

        for (size_t id = 1; id < sinks.size(); id++)
        {
            CAPTURE(id);
            clear_all();
            papper::set_sinks(sinks[id]);
            PAPPER_INFO("to {}", id);
            sync_backend();

            for (size_t other = 1; other < sinks.size(); other++)
            {
                CAPTURE(other);
                CHECK(test_sink(other)->size() == (other == id ? 1 : 0));
            }
        }
    }

    TEST_CASE("high sink ids can be registered and unregistered")
    {
        REQUIRE(sinks.size() == n_sinks);
        clear_all();

        papper::set_sinks(sinks[1]);
        papper::register_sink(sinks[40]);
        papper::register_sink(sinks[199]);
        PAPPER_INFO("a");
        papper::unregister_sink(sinks[40]);
        PAPPER_INFO("b");
        sync_backend();

        CHECK(test_sink(1)->messages()
              == std::vector<std::string>{ "a", "b" });
        CHECK(test_sink(40)->messages() == std::vector<std::string>{ "a" });
        CHECK(test_sink(199)->messages()
              == std::vector<std::string>{ "a", "b" });
        CHECK(test_sink(39)->size() == 0);
        CHECK(test_sink(198)->size() == 0);
    }

    TEST_CASE("all sinks active at once")
    {
        REQUIRE(sinks.size() == n_sinks);
        clear_all();

        for (size_t id = 1; id < sinks.size(); id++)
        {
            papper::register_sink(sinks[id]);
        }
        papper::unregister_sink(sinks[0]);
        PAPPER_INFO("everyone");
        sync_backend();

        for (size_t id = 1; id < sinks.size(); id++)
        {
            CAPTURE(id);
            CHECK(test_sink(id)->messages()
                  == std::vector<std::string>{ "everyone" });
        }
    }

} // TEST_SUITE("ManySinks")
