# Setup: home address / city / ZIP entry with free geocoding (2026-12-17)

Branch `grok/setup-address-geocode` from `codex/integration` @ 2874239. Owner: Grok (Flight Core).

## Behaviour
- **Setup portal** (`flight_portal.c`, `main/portal.c`): the location field is now
  *Home location (address, ZIP, or lat, lon)* (placeholder `123 Main St, Tucson, AZ`, max 95 chars).
  `flight_location_classify` decides:
  - valid `lat, lon` / `lat lon` / `lat;lon` (decimal only, finite, in range) -> saved immediately, as before;
  - numeric-looking input that is not usable (`91, 0`, `1,2,3`, `nan,1`, `0x10, 5`, `12`) -> rejected with a clear message, never geocoded;
  - anything else (street address, city/state, ZIP or ZIP+4) -> trimmed, whitespace collapsed, control/markup bytes and invalid UTF-8 rejected, 2..95 bytes.
- The board has no internet on the setup AP, so an address is stored in NVS (`flight_ui/home_query`), Wi-Fi is saved and the board restarts.
  Once online (Wi-Fi + SNTP), the app task resolves it: **Nominatim** (`format=jsonv2&limit=1`, User-Agent
  `AirspacePersonalFlightTracker/1.0 (https://github.com/KtotheG/Flight)`), then **Open-Meteo** geocoding as fallback.
  Coordinates are parsed strictly (finite, +-90/+-180) and written through the existing `core_loc_setup` /
  `core_loc_relocate_explicit` path (drift/boot guards unchanged). Then the pending address is erased and setup finishes (restart as before).
- **Failure handling**: no match from both providers -> pending address cleared, stored home untouched, a clear error
  on the setup page, the setup screen and the phone page (`Address not found: "...". Check it, or enter a ZIP code or latitude, longitude.`).
  Transport/HTTP/parse failure -> address kept, retry backoff 15 s ... 10 min, status shown. While no home exists the setup AP
  stays up (APSTA), so the user can always re-enter Wi-Fi or location. Explicit coordinates (portal, phone, on-device dialog) supersede a pending address.
- **Paired phone page** (`main/phone.c`): new *Home location* form (`h=`), accepts address / city / ZIP / `lat, lon`.
  Coordinates apply immediately; addresses are queued to the app task and resolved right away (device already online). The page shows
  the status (escaped) and auto-refreshes every 4 s while a lookup is pending; invalid input gets a 400 with a clear message.

## Verification (box, 2026-12-17)
```
CJSON_DIR=<cJSON v1.7.19> bash host_tests/phone/run_tests.sh   # rc=0, -Wall -Wextra -Werror -pedantic, ASan+UBSan
  color: PASS
  altitude filter, find and trail tests passed
  symbol + alert tests passed
  portal parse, page escaping and captive DNS tests passed
  home location classify, URL encoding, Nominatim/Open-Meteo parsing and resolver tests passed
  Production phone handlers passed with simulated HTTP and network interfaces
python3 host_tests/network/test_lost_ip.py                     # rc=0 (production network.c with the User-Agent change)
bash host_tests/data/run_tests.sh                              # rc=0
bash host_tests/core/run_tests.sh                              # rc=0, 100% of 4 ctest suites
idf.py (ESP-IDF v5.4.5, esp32p4, sdkconfig.defaults) build    # OK, 0 warnings; app 0x17c850 bytes, 81% partition free
```
New host test `host_tests/phone/test_geocode.c`: classification (negative coords, whitespace, street numbers vs coords, ZIP/ZIP+4,
UTF-8, unsafe bytes, 95/96-byte bounds), RFC 3986 encoding and overflow, exact provider URLs, Nominatim/Open-Meteo parsing (valid,
empty, malformed, trailing garbage, out-of-range, missing/typed-wrong fields, label truncation at UTF-8 boundaries), the resolver
with a scripted transport (fallback order, NOT_FOUND vs UNAVAILABLE, no network for coordinates) and four fixtures captured from the
live services on 2026-12-17 (`host_tests/phone/fixtures/`). Portal and phone handler tests cover address vs `lat, lon` submission.

Live check (box -> real services, same parser): `85701` -> Nominatim 32.222081, -110.971372; `123 Main St, Tucson, AZ` -> 32.275182, -111.001350;
`Tucson, AZ` / `85701` -> Open-Meteo 32.22174, -110.92648; nonsense -> `[]` / no `results` = not found.

## Limits
- Not run on the physical Waveshare 7B (not delivered yet). On-device *Set home location* dialog stays numeric (coordinates).
- Nominatim free-form search picks its best match; a bare ZIP outside the US may need a country (e.g. `75001 France`).

## Greptile round 1 (head ad08fcb) -> fixed in the next commit
- P1 stale address could undo newer coordinates after restart: every explicit coordinate save (portal, phone, on-device
  dialog) now erases `home_query` in NVS *before* writing the home, and refuses the save if the erase fails.
- P2 lookup stalled the UI: providers are asked on separate loop passes (one 7 s HTTPS request per pass, like other fetches).
- P2 retry deadline: measured from after the failed request.
- P2 phone status race: "pending" is published before the command is queued and restored if the queue is busy.
- Setup text is now composed only on the app task (start_wifi just publishes AP name/password and setup_active).

## Greptile round 2 (head 6c4ff9e, 5/5) -> fixed in the next commit
- P2 busy-queue restore could overwrite a result the app task published meanwhile: the phone status now carries a
  version counter; the restore happens only if nothing was written since (host test covers both cases).
