#pragma once

#include "envoy/extensions/filters/http/deadline/v3/deadline.pb.h"
#include "envoy/extensions/filters/http/deadline/v3/deadline.pb.validate.h"

#include "source/extensions/filters/http/common/factory_base.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace Deadline {

/**
 * Config registration for the deadline filter. @see NamedHttpFilterConfigFactory.
 */
class DeadlineConfig
    : public Common::UnifiedFactoryBase<envoy::extensions::filters::http::deadline::v3::Deadline> {
public:
  DeadlineConfig() : UnifiedFactoryBase("envoy.filters.http.deadline") {}

private:
  absl::StatusOr<Http::FilterFactoryCb> createFilterFactoryTyped(
      const envoy::extensions::filters::http::deadline::v3::Deadline& proto_config,
      Server::Configuration::GenericFactoryContext& context) override;
};

} // namespace Deadline
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
