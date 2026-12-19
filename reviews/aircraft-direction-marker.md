# Aircraft silhouettes

The map uses one shared top-down airplane silhouette with a fuselage,
swept wings, nose and tailplane. The symbol rotates clockwise from true north
using reported true heading first and ground track when heading is absent.
Without either bearing, a fixed reference silhouette and a question mark in
the callsign label show that its orientation is unknown.

The centered airplane uses a nose-to-tail span of 25 px at 25 NM, proportional
to the inverse of range, rounded and limited to 12–40 px. The fixed 94×66 px
button remains tappable independently of scale. Flight's existing accent
setting colors the airplane, rings, sweep and circular selection halo. A black edge
and dark callsign tag retain detail over bright imagery. The two shared A8 masks use
4,608 bytes of flash. Each visible aircraft submits two draw tasks without
expanding a packed mask at runtime. An unchanged bearing, tint and scale do
not trigger a new icon invalidation.
Position polling and freshness policy are unchanged.

The host test samples the actual SDL framebuffer through all nine ranges.
It checks scale, projection from a fixed geographic coordinate, clockwise
rotation, true-heading precedence, fallback to ground track, unknown
direction, day/night photo contrast, and touch selection outside the
smallest visual symbol. Existing inspector, fallback clipping, weather,
theme, color, phone dispatch and cache tests still apply.

```sh
cmake --build build/simulator --parallel
ctest --test-dir build/simulator --output-on-failure
CJSON_DIR=/path/to/cjson bash host_tests/data/run_tests.sh
```

To save frame evidence, use `SDL_VIDEODRIVER=dummy` with
`FLIGHT_SIM_AIRCRAFT_DIR` set to an existing directory and run
`flight_simulator --test`. Captures use a fixed simulated Tucson track.
