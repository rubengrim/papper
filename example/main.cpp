#include <cstdlib>
#include <fcntl.h>
#include <string_view>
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

    auto dsink = papper::get_default_sink();
    auto fsink
        = papper::get_or_create_sink<papper::FileSink>("fsink", "test.log");
    papper::set_filter(papper::filter::all_of(tag1, tag2, tag3));
    papper::make_exclusive(tag1, fsink);
    papper::clear_exclusivity(tag1);

    PAPPER_WARN(tag1 | tag2 | tag3, "message 1");
    PAPPER_WARN(tag1 | tag2, "message 2");

    PAPPER_ERROR(tag1 | tag2 | tag3, "message 1");
    PAPPER_ERROR(tag1 | tag2, "message 2");

    papper::flush();

    PAPPER_INFO(tag1 | tag2 | tag3, "after");
}
