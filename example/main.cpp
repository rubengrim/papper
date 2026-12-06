#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

#include "papper/papper.h"

using namespace papper::detail;

int main()
{
    papper::set_thread_name("tråååd");
    papper::set_pattern<"PATTERN1 {thread}">();

    papper::SinkRef sink1 = papper::get_or_create_sink<ConsoleSink>("sink1");
    papper::SinkRef sink2 = papper::get_or_create_sink<ConsoleSink>("sink2");

    papper::set_sinks(sink1);
    // sink2->set_pattern<"{color:red}PATTERN2 {message}{color:reset}">();

    PAPPER_DEBUG("hello");
    PAPPER_DEBUG("no color");

    PAPPER_DEBUG("hello");
    PAPPER_DEBUG("no color");
}
