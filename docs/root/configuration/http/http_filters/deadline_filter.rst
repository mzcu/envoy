.. _config_http_filters_deadline:

Deadline Filter
===============

* This filter should be configured with the type URL ``type.googleapis.com/envoy.extensions.filters.http.deadline.v3.Deadline``.
* :ref:`v3 API reference <envoy_v3_api_msg_extensions.filters.http.deadline.v3.Deadline>`

.. attention::

   This filter is alpha and experimental. It is currently under active development.

The deadline filter reads a deadline from a request header (for example the Finagle deadline
header ``finagle-ctx-com.twitter.finagle.deadline``), computes the remaining budget, and
publishes it as dynamic metadata and filter state. When enforcement is enabled, requests whose
deadline has already passed are rejected with ``408 Request Timeout``.

The deadline header is never removed or rewritten, so deadlines keep propagating to upstream
services unchanged.

The filter looks for the configured
:ref:`sources <envoy_v3_api_field_extensions.filters.http.deadline.v3.Deadline.sources>` in
order and uses the first one whose header is present. If that header's value cannot be parsed
in the configured format, the request is forwarded without deadline metadata and the failure is
counted in the ``deadline_invalid`` statistic. A request that carries none of the configured
headers is forwarded untouched: enforcement never rejects a request without a deadline.

When a deadline is found, the remaining budget (``remaining_ms``) and the absolute deadline
(``deadline_epoch_ms``, milliseconds since the Unix epoch) are written to:

* the ``envoy.filters.http.deadline`` dynamic metadata namespace, readable from access logs
  with ``%DYNAMIC_METADATA()``, from tracing custom tags, and from RBAC or other CEL
  expressions over ``metadata``;
* a filter state object named ``envoy.filters.http.deadline`` carrying the same two values as
  fields, readable from access logs with ``%FILTER_STATE()`` and by filters later in the chain.

The header value is parsed according to the configured ``format``:

* ``EPOCH_SECONDS``: Unix epoch time in seconds.
* ``EPOCH_MILLISECONDS``: Unix epoch time in milliseconds.
* ``EPOCH_NANOSECONDS``: Unix epoch time in nanoseconds.
* ``DURATION_MILLISECONDS``: a duration in milliseconds relative to the time the filter ran;
  the absolute deadline is computed as now + duration.

Values that are not valid integers, or whose conversion would overflow a 64-bit integer, are
treated as unparseable.

Enforcement
-----------

When :ref:`enforce <envoy_v3_api_field_extensions.filters.http.deadline.v3.Deadline.enforce>` is true and the computed ``remaining_ms`` is negative, the
filter rejects the request with ``408 Request Timeout`` (local reply details
``deadline_exceeded``) instead of forwarding it. Enforcement happens when the filter runs: a
request that is within its deadline at that point but exceeds it later is not rejected by this
filter.

Example configuration
---------------------

.. yamlinclude:: _include/deadline-filter.yaml
    :emphasize:
       static_resources.listeners[name=listener_0]
          filter_chains[0]
          filters[name=envoy.filters.network.http_connection_manager]
          typed_config.http_filters[name=envoy.filters.http.deadline]

Statistics
----------

The deadline filter outputs the following statistics under its statistics scope:

.. csv-table::
  :header: Name, Type, Description
  :widths: 1, 1, 2

  deadline_exceeded, Counter, Requests rejected with 408 because their deadline had already passed (requires enforce)
  deadline_invalid, Counter, Requests whose deadline header was present but could not be parsed
