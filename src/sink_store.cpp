#include "papper/detail/sink_store.h"

#include "papper/detail/pattern_formatter.h"

namespace papper::detail
{

SinkStore& SinkStore::get_or_create_instance()
{
    static SinkStore* instance = new SinkStore{};
    return *instance;
}

SinkStore::SinkStore()
{
    // Set defaults
    _min_level_default = LogLevel::Trace;
    _filter_fn_default
        = nullptr; // null means all events pass through the filter
    _formatter_default = std::make_unique<
        PatternFormatter<PAPPER_DEFAULT_FORMATTER_PATTERN>>();
    _colors_default = ColorConfig{};
    _colors_enabled_default = true;
}

}
