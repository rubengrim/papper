// Integration test for removing the default sink before the backend has
// started. Kept in a separate process since the backend can only be started
// once

#include <doctest/doctest.h>

#include "helpers/test_helpers.h"
#include "papper/papper.h"

using namespace papper_test;

TEST_CASE("the default sink can be removed before the backend has started")
{
    auto default_sink = papper::get_default_sink();
    REQUIRE(default_sink->get_id() == 0);

    // Starts the backend, which activates the default sink
    papper::remove_sink(default_sink);
    sync_backend();

    // Creating a sink of another type with the same name only works if the
    // backend didn't create another default sink
    auto sink = papper::get_or_create_sink<TestSink>("papper_default_sink");
    REQUIRE(sink != nullptr);
    CHECK(sink->get_id() == 0);
}
