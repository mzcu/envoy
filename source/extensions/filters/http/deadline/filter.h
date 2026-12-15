#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "envoy/extensions/filters/http/deadline/v3/deadline.pb.h"
#include "envoy/http/filter.h"
#include "envoy/stats/stats_macros.h"
#include "envoy/stream_info/filter_state.h"

#include "source/common/common/logger.h"
#include "source/common/http/header_map_impl.h"
#include "source/extensions/filters/http/common/pass_through_filter.h"

#include "absl/strings/string_view.h"
#include "fmt/format.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace Deadline {

using ProtoConfig = envoy::extensions::filters::http::deadline::v3::Deadline;
using ValueFormat = envoy::extensions::filters::http::deadline::v3::Deadline::Source::ValueFormat;

// Dynamic metadata namespace and filter state key written by the filter.
inline constexpr char DeadlineMetadataNamespace[] = "envoy.filters.http.deadline";
inline constexpr char DeadlineFilterStateKey[] = "envoy.filters.http.deadline";

// Field names shared by the dynamic metadata entries and the filter state object.
inline constexpr char RemainingMsKey[] = "remaining_ms";
inline constexpr char DeadlineEpochMsKey[] = "deadline_epoch_ms";

/**
 * All stats for the deadline filter. @see stats_macros.h
 */
#define ALL_DEADLINE_FILTER_STATS(COUNTER)                                                         \
  COUNTER(deadline_exceeded)                                                                       \
  COUNTER(deadline_invalid)

/**
 * Wrapper struct for deadline filter stats. @see stats_macros.h
 */
struct DeadlineFilterStats {
  ALL_DEADLINE_FILTER_STATS(GENERATE_COUNTER_STRUCT)
};

/**
 * Filter state object carrying the computed deadline values. Available to
 * access log formatters (``%FILTER_STATE()``) and to filters later in the
 * chain.
 */
class DeadlineState : public StreamInfo::FilterState::Object {
public:
  DeadlineState(int64_t remaining_ms, int64_t deadline_epoch_ms)
      : remaining_ms_(remaining_ms), deadline_epoch_ms_(deadline_epoch_ms) {}

  // StreamInfo::FilterState::Object
  std::optional<std::string> serializeAsString() const override {
    return fmt::format("remaining_ms={},deadline_epoch_ms={}", remaining_ms_, deadline_epoch_ms_);
  }
  bool hasFieldSupport() const override { return true; }
  StreamInfo::FilterState::Object::FieldType getField(absl::string_view name) const override {
    if (name == RemainingMsKey) {
      return remaining_ms_;
    }
    if (name == DeadlineEpochMsKey) {
      return deadline_epoch_ms_;
    }
    return absl::monostate{};
  }

private:
  const int64_t remaining_ms_;
  const int64_t deadline_epoch_ms_;
};

/**
 * A deadline source resolved at configuration time: the header name is
 * pre-lowercased and the value format is fixed.
 */
struct ParsedSource {
  Http::LowerCaseString header;
  ValueFormat format;
};

/**
 * Filter configuration, resolved once at configuration time.
 */
class Config {
public:
  static std::shared_ptr<Config> create(const ProtoConfig& proto_config, Stats::Scope& scope);

  const std::vector<ParsedSource>& sources() const { return sources_; }
  bool enforce() const { return enforce_; }
  const DeadlineFilterStats& stats() const { return stats_; }

  Config(std::vector<ParsedSource> sources, bool enforce, DeadlineFilterStats stats)
      : sources_(std::move(sources)), enforce_(enforce), stats_(std::move(stats)) {}

private:
  const std::vector<ParsedSource> sources_;
  const bool enforce_;
  const DeadlineFilterStats stats_;
};

/**
 * Deadline filter: reads a deadline from a configured request header, exposes
 * the remaining budget as dynamic metadata and filter state, and optionally
 * rejects requests whose deadline has already passed with a 408.
 */
class DeadlineFilter : public Http::PassThroughDecoderFilter,
                       public Logger::Loggable<Logger::Id::filter> {
public:
  explicit DeadlineFilter(std::shared_ptr<Config> config) : config_(std::move(config)) {}

  // Http::StreamDecoderFilter
  Http::FilterHeadersStatus decodeHeaders(Http::RequestHeaderMap& headers, bool) override;

private:
  const std::shared_ptr<Config> config_;
};

} // namespace Deadline
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
