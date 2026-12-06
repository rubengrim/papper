#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

#include "papper/detail/level.h"
#include "papper/papper.h"

using namespace papper::detail;

int main()
{
    papper::SinkRef sink1 = papper::get_or_create_sink<ConsoleSink>("sink1");
    papper::SinkRef sink2 = papper::get_or_create_sink<ConsoleSink>("sink2");
    papper::set_sinks(sink1, sink2);

    sink1->set_pattern<"sink1: {message}">();
    sink2->set_pattern<"sink2: {message}">();

    PAPPER_DEBUG("båda syns");

    sink1->set_min_level(papper::LogLevel::Warn);
    PAPPER_DEBUG("bara tvåan syns")

    papper::set_min_level(papper::LogLevel::Trace);
    PAPPER_DEBUG("båda syns igen")
}
