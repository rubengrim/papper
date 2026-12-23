#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unistd.h>

#include "papper/console_sink.h"
#include "papper/detail/field.h"
#include "papper/file_sink.h"
#include "papper/filter.h"
#include "papper/level.h"
#include "papper/papper.h"
#include "papper/tag.h"

int main()
{
    constexpr papper::Tag tag1{ "life" };
    constexpr papper::Tag tag2{ "kind" };
    constexpr papper::Tag tag3{ "tag3" };
    papper::set_pattern<
        "{time}{tags: tags\\: \\{*\\}} {message}{namedfields: [*]}">();

    PAPPER_TRACE(tag1 | tag2, "msg {}", 1, papper::field("namn", "ruben"));
    PAPPER_TRACE("msg {}", 1);
}
