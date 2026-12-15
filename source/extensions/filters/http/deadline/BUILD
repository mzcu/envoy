load(
    "//bazel:envoy_build_system.bzl",
    "envoy_cc_extension",
    "envoy_cc_library",
    "envoy_extension_package",
)

licenses(["notice"])  # Apache 2

# HTTP filter that propagates request deadlines from a header into dynamic
# metadata and filter state, with optional 408 enforcement.
# Public docs: https://envoyproxy.io/docs/envoy/latest/configuration/http/http_filters/deadline_filter

envoy_extension_package()

envoy_cc_library(
    name = "deadline_filter_lib",
    srcs = ["filter.cc"],
    hdrs = ["filter.h"],
    deps = [
        "//envoy/http:codes_interface",
        "//envoy/http:filter_interface",
        "//envoy/http:header_map_interface",
        "//envoy/stats:stats_macros",
        "//envoy/stream_info:filter_state_interface",
        "//source/common/common:fmt_lib",
        "//source/common/common:logger_lib",
        "//source/common/http:header_map_lib",
        "//source/common/protobuf",
        "//source/extensions/filters/http/common:pass_through_filter_lib",
        "@abseil-cpp//absl/strings",
        "@envoy_api//envoy/extensions/filters/http/deadline/v3:pkg_cc_proto",
    ],
)

envoy_cc_extension(
    name = "config",
    srcs = ["config.cc"],
    hdrs = ["config.h"],
    deps = [
        "//envoy/registry",
        "//source/extensions/filters/http/common:factory_base_lib",
        "//source/extensions/filters/http/deadline:deadline_filter_lib",
        "@envoy_api//envoy/extensions/filters/http/deadline/v3:pkg_cc_proto",
    ],
)
