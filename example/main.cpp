#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

#include "papper/detail/file_sink.h"
#include "papper/detail/level.h"
#include "papper/papper.h"

using namespace papper::detail;

int main()
{
    auto sink1 = papper::get_or_create_sink<ConsoleSink>("sink1");
    auto fsink = papper::get_or_create_sink<FileSink>("filesink", "banan.log");

    papper::set_sinks(sink1, fsink);

    // papper::disable_colors();
    // sink1->set_pattern<"sink1: {message}">();
    // sink2->set_pattern<"sink2: {message}">();

    PAPPER_ERROR("banan");

    // PAPPER_ERROR("#renderer #vgeom #init",
    //              "failed to initialize renderer: {}",
    //              err.to_string());
}
