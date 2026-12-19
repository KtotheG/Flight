# Phone session across station IP changes

The phone-control URL is tied to the station address read at pairing. The
production app now retires an active session if that address disappears or
changes. An explicit new pairing creates the current URL and a fresh pairing
path. An unchanged address retains the active phone session until its
existing timeout.

The ESP station can receive a new IP while the network state remains online.
The previous app loop therefore left the unreachable old URL on the display
until timeout. The host test compiles the actual main-loop expiry check and
simulates a DHCP replacement with uninterrupted online state. The test
failed against the original code at the stale-session assertion and passed
after the fix. The same test covers retained pairing on an unchanged address,
fresh pairing after an address change, and timed expiry.

- **HOST**: `CJSON_DIR=/workspace/flight-cjson bash host_tests/phone/run_tests.sh`
  passed, including all existing route and form controls.
- **HOST**: the full portable data/dispatch suite passed.
- **TARGET compile**: the modified production `main.c` and `phone.c` compiled
  against early and rev3 ESP-IDF 5.4.5 build flags and the pinned headers.
  Complete firmware CI and DHCP replacement on physical hardware remain
  separate evidence.
