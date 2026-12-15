#include "source/extensions/filters/http/deadline/filter.h"

#include <chrono>
#include <limits>
#include <optional>
#include <string>

#include "envoy/http/codes.h"

#include "source/common/protobuf/protobuf.h"

#include "absl/strings/numbers.h"
#include "absl/strings/string_view.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace Deadline {

namespace {

// Converts a deadline header value to milliseconds since the Unix epoch.
// Returns nullopt when the value is not a valid integer or when the conversion
// would overflow int64_t; callers treat that as an unparseable deadline.
std::optional<int64_t> parseDeadlineEpochMillis(absl::string_view value, ValueFormat format,
                                                SystemTime now) {
  int64_t raw = 0;
  if (!absl::SimpleAtoi(value, &raw)) {
    return std::nullopt;
  }

  const int64_t now_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
  constexpr int64_t kMax = std::numeric_limits<int64_t>::max();
  constexpr int64_t kMin = std::numeric_limits<int64_t>::min();

  switch (format) {
  case ProtoConfig::Source::EPOCH_SECONDS:
    if (raw > kMax / 1000 || raw < kMin / 1000) {
      return std::nullopt;
    }
    return raw * 1000;
  case ProtoConfig::Source::EPOCH_MILLISECONDS:
    return raw;
  case ProtoConfig::Source::EPOCH_NANOSECONDS:
    return raw / 1000000;
  case ProtoConfig::Source::DURATION_MILLISECONDS:
    // Reject values whose sum with the current time would overflow instead of
    // wrapping into a bogus deadline.
    if ((raw > 0 && now_ms > kMax - raw) || (raw < 0 && now_ms < kMin - raw)) {
      return std::nullopt;
    }
    return now_ms + raw;
  default:
    // UNDEFINED is rejected by configuration validation; treat it as
    // unparseable here as well.
    return std::nullopt;
  }
}

} // namespace

std::shared_ptr<Config> Config::create(const ProtoConfig& proto_config, Stats::Scope& scope) {
  std::vector<ParsedSource> sources;
  sources.reserve(proto_config.sources_size());
  for (const auto& source : proto_config.sources()) {
    sources.push_back(ParsedSource{Http::LowerCaseString(source.header()), source.format()});
  }

  // Statistics are rooted at the filter chain's scope, which already carries
  // the configured stat prefix.
  DeadlineFilterStats stats{ALL_DEADLINE_FILTER_STATS(POOL_COUNTER(scope))};
  return std::make_shared<Config>(std::move(sources), proto_config.enforce(), std::move(stats));
}

Http::FilterHeadersStatus DeadlineFilter::decodeHeaders(Http::RequestHeaderMap& headers, bool) {
  for (const auto& source : config_->sources()) {
    const auto entries = headers.get(source.header);
    if (entries.empty()) {
      continue;
    }
    const auto* entry = entries[0];

    const auto now = decoder_callbacks_->streamInfo().timeSource().systemTime();
    const auto deadline_epoch_ms =
        parseDeadlineEpochMillis(entry->value().getStringView(), source.format, now);
    if (!deadline_epoch_ms.has_value()) {
      config_->stats().deadline_invalid_.inc();
      ENVOY_LOG(debug, "deadline filter: unparseable value in header '{}'", source.header.get());
      // Fail open: forward the request without deadline metadata.
      return Http::FilterHeadersStatus::Continue;
    }

    const int64_t now_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    const int64_t remaining_ms = *deadline_epoch_ms - now_ms;

    Protobuf::Struct metadata;
    auto* fields = metadata.mutable_fields();
    (*fields)[RemainingMsKey].set_number_value(static_cast<double>(remaining_ms));
    (*fields)[DeadlineEpochMsKey].set_number_value(static_cast<double>(*deadline_epoch_ms));
    decoder_callbacks_->streamInfo().setDynamicMetadata(DeadlineMetadataNamespace, metadata);

    decoder_callbacks_->streamInfo().filterState()->setData(
        DeadlineFilterStateKey, std::make_shared<DeadlineState>(remaining_ms, *deadline_epoch_ms),
        StreamInfo::FilterState::LifeSpan::Request);

    if (config_->enforce() && remaining_ms < 0) {
      config_->stats().deadline_exceeded_.inc();
      decoder_callbacks_->sendLocalReply(Http::Code::RequestTimeout, "deadline exceeded", nullptr,
                                         std::nullopt, "deadline_exceeded");
      return Http::FilterHeadersStatus::StopIteration;
    }
    return Http::FilterHeadersStatus::Continue;
  }

  // No configured deadline header is present: nothing to record or enforce.
  return Http::FilterHeadersStatus::Continue;
}

} // namespace Deadline
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
