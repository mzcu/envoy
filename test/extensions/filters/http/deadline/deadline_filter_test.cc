#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <variant>

#include "envoy/extensions/filters/http/deadline/v3/deadline.pb.h"
#include "envoy/http/codes.h"

#include "source/common/http/header_map_impl.h"
#include "source/common/protobuf/utility.h"
#include "source/common/stream_info/filter_state_impl.h"
#include "source/extensions/filters/http/deadline/config.h"
#include "source/extensions/filters/http/deadline/filter.h"

#include "test/mocks/http/mocks.h"
#include "test/mocks/server/factory_context.h"
#include "test/test_common/simulated_time_system.h"
#include "test/test_common/utility.h"

#include "gmock/gmock.h"
#include "gtest/gtest.h"

using testing::_;
using testing::NiceMock;
using testing::ReturnRef;
using testing::SaveArg;

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace Deadline {
namespace {

using ProtoConfig = envoy::extensions::filters::http::deadline::v3::Deadline;

class DeadlineFilterTest : public testing::Test {
public:
  DeadlineFilterTest() {
    time_system_.setSystemTime(std::chrono::milliseconds(kNowMs));
    ON_CALL(decoder_callbacks_.stream_info_, timeSource()).WillByDefault(ReturnRef(time_system_));
    ON_CALL(decoder_callbacks_.stream_info_, filterState()).WillByDefault(ReturnRef(filter_state_));
  }

  void initializeFilter(const std::string& yaml) {
    ProtoConfig config;
    TestUtility::loadFromYaml(yaml, config);
    config_ = Config::create(config, *stats_.rootScope());
    filter_ = std::make_shared<DeadlineFilter>(config_);
    filter_->setDecoderFilterCallbacks(decoder_callbacks_);
  }

  Http::TestRequestHeaderMapImpl defaultHeaders() {
    return {{":method", "GET"}, {":path", "/"}, {":scheme", "http"}, {":authority", "example.com"}};
  }

  // Arms the capture of the struct passed to setDynamicMetadata().
  void expectMetadataCapture() {
    metadata_.Clear();
    EXPECT_CALL(decoder_callbacks_.stream_info_, setDynamicMetadata(_, _))
        .WillOnce(SaveArg<1>(&metadata_));
  }

  void verifyDeadlineMetadata(double remaining_ms, double deadline_epoch_ms) const {
    ASSERT_EQ(2, metadata_.fields().size());
    EXPECT_DOUBLE_EQ(remaining_ms, metadata_.fields().at("remaining_ms").number_value());
    EXPECT_DOUBLE_EQ(deadline_epoch_ms, metadata_.fields().at("deadline_epoch_ms").number_value());
  }

  void verifyFilterState(int64_t remaining_ms, int64_t deadline_epoch_ms) const {
    const auto* state = filter_state_->getDataReadOnly<DeadlineState>(DeadlineFilterStateKey);
    ASSERT_NE(nullptr, state);
    EXPECT_EQ(remaining_ms, std::get<int64_t>(state->getField(RemainingMsKey)));
    EXPECT_EQ(deadline_epoch_ms, std::get<int64_t>(state->getField(DeadlineEpochMsKey)));
  }

  uint64_t findCounter(const std::string& name) {
    const auto counter = TestUtility::findCounter(stats_, name);
    return counter != nullptr ? counter->value() : 0;
  }

  // Fixed simulated "now" in milliseconds since the epoch. Small on purpose so
  // every derived value in these tests stays exact and obvious.
  static constexpr int64_t kNowMs = 60000;

  Stats::IsolatedStoreImpl stats_;
  Event::SimulatedTimeSystem time_system_;
  StreamInfo::FilterStateSharedPtr filter_state_{
      std::make_shared<StreamInfo::FilterStateImpl>(StreamInfo::FilterState::LifeSpan::Request)};
  Protobuf::Struct metadata_;
  NiceMock<Http::MockStreamDecoderFilterCallbacks> decoder_callbacks_;
  std::shared_ptr<Config> config_;
  std::shared_ptr<DeadlineFilter> filter_;
};

TEST_F(DeadlineFilterTest, NoDeadlineHeader) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_MILLISECONDS
)EOF");

  auto headers = defaultHeaders();
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  EXPECT_FALSE(filter_state_->hasData<DeadlineState>(DeadlineFilterStateKey));
  EXPECT_EQ(0, findCounter("deadline_invalid"));
  EXPECT_EQ(0, findCounter("deadline_exceeded"));
}

TEST_F(DeadlineFilterTest, EpochMillisecondsFutureDeadline) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_MILLISECONDS
)EOF");

  const int64_t deadline_ms = kNowMs + 60000;
  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", std::to_string(deadline_ms));

  expectMetadataCapture();
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  verifyDeadlineMetadata(60000, deadline_ms);
  verifyFilterState(60000, deadline_ms);
}

TEST_F(DeadlineFilterTest, EpochSecondsConversion) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_SECONDS
)EOF");

  const int64_t deadline_ms = kNowMs + 60000;
  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", std::to_string(deadline_ms / 1000));

  expectMetadataCapture();
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  verifyDeadlineMetadata(60000, deadline_ms);
}

TEST_F(DeadlineFilterTest, EpochNanosecondsConversion) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_NANOSECONDS
)EOF");

  const int64_t deadline_ms = kNowMs + 65000;
  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", std::to_string(deadline_ms * 1000000));

  expectMetadataCapture();
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  verifyDeadlineMetadata(65000, deadline_ms);
}

TEST_F(DeadlineFilterTest, DurationMilliseconds) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: DURATION_MILLISECONDS
)EOF");

  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", "45000");

  expectMetadataCapture();
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  verifyDeadlineMetadata(45000, kNowMs + 45000);
  verifyFilterState(45000, kNowMs + 45000);
}

TEST_F(DeadlineFilterTest, MultipleSourcesFirstPresentWins) {
  initializeFilter(R"EOF(
sources:
- header: x-first
  format: EPOCH_SECONDS
- header: x-second
  format: EPOCH_MILLISECONDS
)EOF");

  const int64_t deadline_ms = kNowMs + 60000;
  auto headers = defaultHeaders();
  headers.addCopy("x-second", std::to_string(deadline_ms));

  expectMetadataCapture();
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  verifyDeadlineMetadata(60000, deadline_ms);
}

TEST_F(DeadlineFilterTest, FirstSourceUnparseableFailsOpen) {
  initializeFilter(R"EOF(
sources:
- header: x-first
  format: EPOCH_MILLISECONDS
- header: x-second
  format: EPOCH_MILLISECONDS
)EOF");

  // The first present source wins even when its value is garbage; there is no
  // fallback to later sources.
  auto headers = defaultHeaders();
  headers.addCopy("x-first", "not-a-number");
  headers.addCopy("x-second", std::to_string(kNowMs + 60000));

  EXPECT_CALL(decoder_callbacks_.stream_info_, setDynamicMetadata(_, _)).Times(0);
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  EXPECT_FALSE(filter_state_->hasData<DeadlineState>(DeadlineFilterStateKey));
  EXPECT_EQ(1, findCounter("deadline_invalid"));
}

TEST_F(DeadlineFilterTest, OverflowingEpochSecondsRejected) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_SECONDS
)EOF");

  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", std::to_string(std::numeric_limits<int64_t>::max()));

  EXPECT_CALL(decoder_callbacks_.stream_info_, setDynamicMetadata(_, _)).Times(0);
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  EXPECT_EQ(1, findCounter("deadline_invalid"));
}

TEST_F(DeadlineFilterTest, EnforceExpiredRejectsWith408) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_MILLISECONDS
enforce: true
)EOF");

  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", std::to_string(kNowMs - 1000));

  EXPECT_CALL(decoder_callbacks_, sendLocalReply(Http::Code::RequestTimeout, _, _, _, _));
  EXPECT_EQ(Http::FilterHeadersStatus::StopIteration, filter_->decodeHeaders(headers, false));
  EXPECT_EQ(1, findCounter("deadline_exceeded"));
}

TEST_F(DeadlineFilterTest, EnforceFutureDeadlineContinues) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_MILLISECONDS
enforce: true
)EOF");

  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", std::to_string(kNowMs + 60000));

  EXPECT_CALL(decoder_callbacks_, sendLocalReply(_, _, _, _, _)).Times(0);
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  EXPECT_EQ(0, findCounter("deadline_exceeded"));
}

TEST_F(DeadlineFilterTest, EnforceWithoutHeaderContinues) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_MILLISECONDS
enforce: true
)EOF");

  auto headers = defaultHeaders();
  EXPECT_CALL(decoder_callbacks_, sendLocalReply(_, _, _, _, _)).Times(0);
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
}

TEST_F(DeadlineFilterTest, EnforceInvalidValueFailsOpen) {
  initializeFilter(R"EOF(
sources:
- header: x-deadline
  format: EPOCH_MILLISECONDS
enforce: true
)EOF");

  auto headers = defaultHeaders();
  headers.addCopy("x-deadline", "not-a-number");

  EXPECT_CALL(decoder_callbacks_, sendLocalReply(_, _, _, _, _)).Times(0);
  EXPECT_EQ(Http::FilterHeadersStatus::Continue, filter_->decodeHeaders(headers, false));
  EXPECT_EQ(1, findCounter("deadline_invalid"));
}

TEST(DeadlineConfigTest, EmptySourcesRejected) {
  const std::string yaml = R"EOF(
enforce: true
)EOF";
  ProtoConfig config;
  EXPECT_THROW(TestUtility::loadFromYamlAndValidate(yaml, config), ProtoValidationException);
}

TEST(DeadlineConfigTest, UndefinedFormatRejected) {
  const std::string yaml = R"EOF(
sources:
- header: x-deadline
  format: UNDEFINED
)EOF";
  ProtoConfig config;
  EXPECT_THROW(TestUtility::loadFromYamlAndValidate(yaml, config), ProtoValidationException);
}

TEST(DeadlineConfigTest, EmptyHeaderRejected) {
  const std::string yaml = R"EOF(
sources:
- header: ""
  format: EPOCH_MILLISECONDS
)EOF";
  ProtoConfig config;
  EXPECT_THROW(TestUtility::loadFromYamlAndValidate(yaml, config), ProtoValidationException);
}

TEST(DeadlineConfigTest, FactoryCreatesFilter) {
  const std::string yaml = R"EOF(
sources:
- header: x-deadline
  format: EPOCH_MILLISECONDS
enforce: true
)EOF";
  ProtoConfig config;
  TestUtility::loadFromYamlAndValidate(yaml, config);

  NiceMock<Server::Configuration::MockFactoryContext> context;
  DeadlineConfig factory;
  auto result = factory.createFilterFactoryFromProto(config, "stats", context);
  EXPECT_TRUE(result.ok()) << result.status();
}

} // namespace
} // namespace Deadline
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
