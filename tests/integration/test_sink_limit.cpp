// Integration tests that use up the whole sink store. Kept in a separate
// process since the sink store is a process-wide singleton that can't be
// reset

#include <doctest/doctest.h>

#include <vector>

#include "helpers/test_helpers.h"
#include "papper/papper.h"

using namespace papper_test;

namespace
{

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

TEST_SUITE("SinkLimit")
{

    TEST_CASE("up to PAPPER_MAX_NUM_SINKS sinks can be created")
    {
        // Starts the backend, which creates the default sink with id 0
        sync_backend();
        // Runs once per subcase; the second time the sinks already exist and
        // are looked up again by name
        sinks.clear();
        sinks.push_back(papper::get_default_sink());
        REQUIRE(sinks[0]->get_id() == 0);

        for (int i = 1; i < PAPPER_MAX_NUM_SINKS; i++)
        {
            auto sink = papper::get_or_create_sink<TestSink>(
                "limit_sink_" + std::to_string(i));
            REQUIRE(sink != nullptr);
            CHECK(sink->get_id() == static_cast<uint32_t>(i));
            sinks.push_back(sink);
        }

        SUBCASE("creating one more sink fails")
        {
            DiagnosticCapture diagnostics;
            auto extra = papper::get_or_create_sink<TestSink>("one_too_many");
            CHECK(extra == nullptr);
            CHECK(diagnostics.count(
                      papper::diagnostics::DiagnosticLevel::Warning)
                  == 1);
            CHECK(diagnostics.contains("maximum number of sinks"));
        }

        SUBCASE("existing sinks can still be looked up by name")
        {
            auto existing
                = papper::get_or_create_sink<TestSink>("limit_sink_10");
            CHECK(existing == sinks[10]);
        }
    }

    TEST_CASE("every sink id can be activated on its own")
    {
        REQUIRE(sinks.size() == PAPPER_MAX_NUM_SINKS);

        // In particular ids >= 32 must map to their own bit in the 64 bit mask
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
        REQUIRE(sinks.size() == PAPPER_MAX_NUM_SINKS);
        clear_all();

        papper::set_sinks(sinks[1]);
        papper::register_sink(sinks[40]);
        papper::register_sink(sinks[63]);
        PAPPER_INFO("a");
        papper::unregister_sink(sinks[40]);
        PAPPER_INFO("b");
        sync_backend();

        CHECK(test_sink(1)->messages()
              == std::vector<std::string>{ "a", "b" });
        CHECK(test_sink(40)->messages() == std::vector<std::string>{ "a" });
        CHECK(test_sink(63)->messages()
              == std::vector<std::string>{ "a", "b" });
        // The sinks whose ids share the low 5 bits must not be affected
        CHECK(test_sink(8)->size() == 0);
        CHECK(test_sink(31)->size() == 0);
    }

    TEST_CASE("all sinks active at once")
    {
        REQUIRE(sinks.size() == PAPPER_MAX_NUM_SINKS);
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

} // TEST_SUITE("SinkLimit")
