# Radar rings over photo and radar

UI/integration contract for Grok review. Append a ring-color action to the UI command enum. Store the validated palette index in the existing `flight_ui` NVS namespace as `ring_color` (u8). Existing settings without the key use white. This preference is independent of range, map mode and theme.

Three range rings render above the satellite photo and night imagery, beneath aircraft markers. The outer ring remains 600 px and range selection continues to reproject aircraft. Controls → Settings offers white, cyan, green and amber.

- SDL `touch_workflow` passed at 1024×600, including all four touch selections, restoration and invalid-value fallback. A separate run with native-resolution Tucson imagery verified the rings remain visible over the photo.
- Data parser and freshness regressions passed. The core suite passed all 52 tests with `ASAN_OPTIONS=detect_leaks=0` because LeakSanitizer could not run under the sandbox tracer.
- Both Waveshare 7B ESP32-P4 firmware variants compiled and passed the app partition size check. The installer packager verified both candidate ZIPs.
- Physical display, touch and persistence across board power cycles await hardware validation.
