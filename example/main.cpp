#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <string_view>
#include <thread>
#include <unistd.h>

#include "papper/console_sink.h"
#include "papper/file_sink.h"
#include "papper/filter.h"
#include "papper/level.h"
#include "papper/papper.h"
#include "papper/tag.h"

int main()
{
    constexpr papper::Tag tag1{ "tag1" };
    constexpr papper::Tag tag2{ "tag2" };
    constexpr papper::Tag tag3{ "tag3" };

    // papper::set_backend_clock_resync_interval(std::chrono::seconds{ 10 });
    // papper::set_backend_sleep_duration(std::chrono::seconds{ 4 });

    auto fsink = papper::get_or_create_sink<papper::FileSink>("fsink", stdout);
    fsink->set_flush_buffer_size(900000);
    papper::set_backend_flush_interval(std::chrono::milliseconds{ 1 });

    papper::set_sinks(fsink);

    for (int i = 0; i < 1000; i++)
    {
        PAPPER_TRACE("{}", i);
        std::this_thread::sleep_for(std::chrono::milliseconds{ 250 });
        // papper::flush();
    }
}
