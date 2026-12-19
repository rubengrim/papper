#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <string_view>
#include <thread>
#include <unistd.h>

#include "papper/file_sink.h"
#include "papper/papper.h"
#include "papper/tag.h"

int main()
{
    // std::string str = "banan";
    constexpr papper::Tag tag1{ "physics" };
    // constexpr papper::Tag tag2{ "broad" };
    // constexpr papper::Tag tag3{ "tag3" };
    // constexpr papper::Tag tag4{ "tag4" };
    //
    // PAPPER_TRACE(tag1 | tag2, "processed 153 entities during broad phase");
    // PAPPER_INFO(tag1 | tag2, "processed 153 entities during broad phase");
    // PAPPER_DEBUG(tag1 | tag2, "processed 153 entities during broad phase");
    // PAPPER_WARN(tag1 | tag2, "processed 153 entities during broad phase");
    // PAPPER_ERROR(tag1 | tag2, "processed 153 entities during broad phase");
    // PAPPER_FATAL(tag1 | tag2, "processed 153 entities during broad phase");

    auto fsink = papper::get_or_create_sink<papper::FileSink>(
        "file console sink", stdout);

    papper::set_sinks(fsink);

    for (int i = 0; i < 10000; i++)
    {
        PAPPER_TRACE(tag1, "banan {}", i);
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    }

    int i;
    std::cin >> i;

    // PAPPER_TRACE("fmt_str: {}", fmt_str);
    // for (size_t i = 0; i < ids.count; i++)
    // {
    //     PAPPER_TRACE("found tag: {}", ids.ids[i]);
    // }
}
