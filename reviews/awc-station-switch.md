# AviationWeather.gov station switching

The station-specific METAR and TAF timers used to treat a new airport as
another request for the previous airport. An explicit lookup during the
normal five-minute cadence could show unavailable for that entire interval.

A changed airport can now use the affected AWC endpoint after its
one-minute minimum station-query interval. The usual five-minute cadence
still applies to repeated lookups for the same airport. All AWC calls
continue to share the existing provider backoff and Retry-After behavior.
Area METAR discovery, D-ATIS, ASOS and AWOS retain their existing cadence.

**HOST**: The production scheduling harness reproduced the defect, failing
at the attempted KPHX lookup after the previous KJFK poll. It passed with
the fix and verifies the one-minute boundary, another airport switch within
that interval, normal same-station cadence, correct report identity, and a
429 delay shared between METAR and TAF. The full portable suite passed.

Provider policy reviewed December 13, 2026. AviationWeather.gov asks clients
to space requests, use a custom user agent, and consider actual product
update frequency. The published maximum is 100 requests per minute.
[Source](https://aviationweather.gov/data/api/)

**TARGET compile**: production `main.c` compiled with both P4 profiles
using the pinned ESP-IDF 5.4.5 flags and dependencies. This isolates
translation-unit verification from full target CI and live network tests.
