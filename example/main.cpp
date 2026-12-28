#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unistd.h>

#include "papper/console_sink.h"
#include "papper/detail/globals.h"
#include "papper/detail/pattern_formatter.h"
#include "papper/field.h"
#include "papper/file_sink.h"
#include "papper/filter.h"
#include "papper/json_formatter.h"
#include "papper/level.h"
#include "papper/papper.h"
#include "papper/tag.h"

int main()
{
    constexpr papper::Tag tag1{ "tag1" };
    constexpr papper::Tag tag2{ "tag2" };

    // PAPPER_TRACE(tag1 | tag2, "msg {}", 1, papper::field("namn", "ruben"));

    // papper::get_default_sink()->set_formatter(papper::JsonFormatter{
    //     papper::JsonConfig{ .flatten_named_fields = false } });

    PAPPER_DEBUG(
        tag1 | tag2,
        "size {}",
        sizeof(papper::TagSet),
        papper::field("namn", 0.1f),
        papper::field("timestamp", std::numeric_limits<double>::infinity()));

    // papper::set_formatter<PAPPER_DEFAULT_FORMATTER_PATTERN>();

    PAPPER_DEBUG(tag2,
                 "size: {}",
                 sizeof(papper::TagSetView),
                 papper::field("namn", 2.0f));
}
