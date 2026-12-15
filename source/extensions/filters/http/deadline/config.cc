#include "source/extensions/filters/http/deadline/config.h"

#include "envoy/registry/registry.h"

#include "source/extensions/filters/http/deadline/filter.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace Deadline {

absl::StatusOr<Http::FilterFactoryCb> DeadlineConfig::createFilterFactoryTyped(
    const envoy::extensions::filters::http::deadline::v3::Deadline& proto_config,
    Server::Configuration::GenericFactoryContext& context) {
  auto config = Config::create(proto_config, context.scope());
  return [config](Http::FilterChainFactoryCallbacks& callbacks) -> void {
    callbacks.addStreamDecoderFilter(std::make_shared<DeadlineFilter>(config));
  };
}

/**
 * Static registration for the deadline filter. @see RegisterFactory.
 */
REGISTER_FACTORY(DeadlineConfig, Server::Configuration::NamedHttpFilterConfigFactory);

} // namespace Deadline
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
